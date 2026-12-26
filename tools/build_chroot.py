"""Keep build commands and their helpers inside temporary chroot environments."""
import json
import os
from contextlib import contextmanager
from pathlib import Path
import re
import select
import signal
import stat
import subprocess
import sys
import tempfile
import time
from urllib.parse import urlsplit


def run_logged(args, log, *, retry_downloads=False, **kwargs):
    """Retry pacman fetch failures before any package changes are committed."""
    argv = list(map(str, args))
    for attempt in range(3):
        with log.open('ab') as stream:
            start = stream.tell()
            try:
                return subprocess.run(argv, stdout=stream, stderr=subprocess.STDOUT,
                                      check=True, **kwargs)
            except subprocess.CalledProcessError as error:
                if not retry_downloads:
                    raise
                failure = error
        with log.open('rb') as stream:
            stream.seek(start)
            output = stream.read().decode(errors='replace')
        uncommitted_fetch = ('failed to retrieve some files' in output and
                             'Errors occurred, no packages were upgraded.' in output)
        retryable = uncommitted_fetch and re.search(
            r'^error: failed retrieving file .* : .*'
            r'(?:Operation too slow|timed out|Could not resolve host|'
            r'Failed to connect|Connection reset|returned error: 5[0-9]{2})',
            output, re.M)
        refresh = uncommitted_fetch and ('-Syu' in argv or '-Syyu' in argv) and re.search(
            r'^error: failed retrieving file .* : .*returned error: 404\b', output, re.M)
        if not (retryable or refresh) or attempt == 2:
            print('\n'.join(output.splitlines()[-35:]), file=sys.stderr, flush=True)
            raise failure
        if refresh and '-Syu' in argv:
            argv = ['-Syyu' if arg == '-Syu' else arg for arg in argv]
        delay = 5 * (attempt + 1)
        action = 'Refreshing repository indexes and retrying' if refresh else 'Retrying the transaction'
        print(f'Arch package download failed. {action} in {delay}s.',
              file=sys.stderr, flush=True)
        time.sleep(delay)


@contextmanager
def bind_devices(root, run, tty=False):
    """Expose only basic character devices, including in rootless Podman."""
    # A new tmpfs in a user namespace cannot host usable device nodes, even
    # through individual bind mounts. A private directory in inherited /dev
    # keeps that mount's device semantics without exposing its other devices.
    with tempfile.TemporaryDirectory(prefix='sunuefi-build-', dir='/dev') as folder:
        os.chmod(folder, 0o755)
        mounted = []
        dev = Path(root) / 'dev'
        try:
            run(['mount', '--bind', folder, dev])
            mounted.append(dev)
            for name in ('null', 'zero', 'random', 'urandom', *(('tty',) if tty else ())):
                source = Path('/dev') / name
                if not stat.S_ISCHR(source.stat().st_mode):
                    raise ValueError('Expected a character device: ' + str(source))
                target = dev / name
                target.touch()
                run(['mount', '--bind', source, target])
                mounted.append(target)
            yield
        finally:
            for path in reversed(mounted):
                run(['umount', '--recursive', path])


def guest_command(root, args):
    """Keep a build command's descendants in its own process namespace."""
    root = Path(root)
    return ['unshare', '--pid', '--fork', '--kill-child',
            '--mount-proc=' + str(root / 'proc'), 'chroot', str(root),
            *map(str, args)]


def arch_mirror_url(url):
    address = urlsplit(url)
    if (address.scheme != 'https' or not address.hostname or address.username is not None or
            '?' in url or '#' in url or any(char.isspace() for char in url)):
        raise ValueError('The Arch Linux ARM build mirror must be a public HTTPS URL')
    return url.rstrip('/')


def arch_mirror_urls(urls):
    """Validate the ordered Arch Linux ARM build mirrors."""
    if not isinstance(urls, (list, tuple)) or not urls:
        raise ValueError('The Arch Linux ARM build mirrors must be a nonempty HTTPS list')
    return [arch_mirror_url(url) for url in urls]


def pacman_build_config(root, *, mirrors=None):
    """Select Arch build mirrors without editing the installed configuration."""
    root = Path(root)
    if mirrors is None and root.name == 'rootfs':
        manifest = root.parent / 'manifest.json'
        if manifest.is_file():
            record = json.loads(manifest.read_text())
            if record.get('distro') == 'arch':
                mirrors = record.get('pacman_build_mirrors')
                if mirrors is None and record.get('pacman_build_mirror'):
                    mirrors = [record['pacman_build_mirror']]

    text = (root / 'etc/pacman.conf').read_text()
    # The host mount paths are not reachable from the build chroot.
    text = re.sub(r'^\s*CheckSpace\s*$', '# CheckSpace (build chroot)', text, flags=re.M)
    if mirrors is None:
        return text
    servers = [mirror + '/$arch/$repo' for mirror in arch_mirror_urls(mirrors)]
    text, includes = re.subn(r'^([ \t]*)Include[ \t]*=[ \t]*/etc/pacman\.d/mirrorlist[ \t]*(?:#.*)?$',
                            lambda match: '\n'.join(match[1] + 'Server = ' + server
                                                    for server in servers), text, flags=re.M)
    if not includes:
        raise ValueError('Arch Linux ARM configuration does not include /etc/pacman.d/mirrorlist')
    return text


def remove_pacman_sockets(root):
    """Remove dead IPC endpoints, not pacman's keys, trust or package state."""
    directory = Path(root) / 'etc/pacman.d/gnupg'
    for path in directory.glob('S.*'):
        if stat.S_ISSOCK(path.lstat().st_mode):
            path.unlink()


def stop_helpers(root):
    """Terminate only processes whose chroot is this build's root directory."""
    root = Path(root).resolve()
    if root == Path('/'):
        raise ValueError('Refusing to stop processes in the host root')
    pending = {}
    poller = select.poll()
    try:
        for proc in Path('/proc').glob('[0-9]*'):
            fd = None
            try:
                if not (proc / 'root').samefile(root):
                    continue
                fd = os.pidfd_open(int(proc.name))
                # The PID may have exited or been reused while opening it.
                if not (proc / 'root').samefile(root):
                    os.close(fd)
                    continue
                print(f'Stopping build helper {proc.name} in {root}', file=sys.stderr)
                signal.pidfd_send_signal(fd, signal.SIGTERM)
                poller.register(fd, select.POLLIN)
                pending[fd] = proc.name
            except (FileNotFoundError, ProcessLookupError, PermissionError):
                if fd is not None:
                    os.close(fd)
        # GnuPG's --kill command requests shutdown but need not wait for exit.
        # pidfds let us wait without confusing zombies or reused PIDs.
        for timeout, terminate in ((2000, False), (1000, True)):
            if not pending:
                break
            if terminate:
                for fd in pending:
                    try:
                        signal.pidfd_send_signal(fd, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
            deadline = time.monotonic() + timeout / 1000
            while pending:
                remaining = max(0, int((deadline - time.monotonic()) * 1000))
                for fd, _ in poller.poll(remaining):
                    poller.unregister(fd)
                    os.close(fd)
                    del pending[fd]
                if time.monotonic() >= deadline:
                    break
        if pending:
            raise RuntimeError(f'Build helpers did not exit: {list(pending.values())}')
    finally:
        for fd in pending:
            os.close(fd)
