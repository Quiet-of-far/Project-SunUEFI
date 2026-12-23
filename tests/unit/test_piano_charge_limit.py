"""Run the actual added charger-policy C functions against failing I/O boundaries."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
PATCH = ROOT / 'patches/linux/7.3/0773-LOCAL-power-piano-charge-limit.patch'


def patched_function(name):
    source = '\n'.join(line[1:] for line in PATCH.read_text().splitlines()
                       if line.startswith(('+', ' ')) and not line.startswith('+++'))
    prefix = ('static bool ' if name == 'piano_mca_charge_stopped' else
              'static void ' if name == 'piano_mca_charge_limit_poll' else 'static int ')
    start = source.index(prefix + name + '(')
    begin = source.index('{', start)
    while ';' in source[start:begin]:
        start = source.index(prefix + name + '(', start + 1)
        begin = source.index('{', start)
    depth = 1
    end = begin + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


PRELUDE = r'''
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <errno.h>
#include <string.h>
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x,v) ((x)=(v))
#define ARRAY_SIZE(x) ((int)(sizeof(x)/sizeof((x)[0])))
#define max(a,b) ((a)>(b)?(a):(b))
#define POWER_SUPPLY_PROP_CAPACITY 0
#define POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD 1
enum power_supply_property { UNUSED_PROPERTY = 9 };
union power_supply_propval { int intval; };
struct power_supply { int unused; };
struct power_supply_ext { int unused; };
struct piano_mca {
    unsigned charge_end, skin_idle_poll_ms;
    bool charge_limit_latched, charge_limit_hold, inhibit_charge;
    bool policy_stopped, policy_suspended;
    void *client;
    struct power_supply *pack;
    int poll, policy_lock;
};
static bool charge_policy=true, cp_charge=true, charge_current=true;
static const char *piano_mca_supplied_to[] = {"gauge0", "gauge1"};
static struct power_supply gauges[2];
static int soc[2], gauge_error, missing_gauge, pause_error, pauses, notifications;
static int system_freezable_wq;
static unsigned pmic_glink_get_generation(void *client) { (void)client; return 7; }
static unsigned piano_mca_connection_generation(struct piano_mca *m) { (void)m; return 8; }
static struct power_supply *power_supply_get_by_name(const char *name) {
    int i = !strcmp(name, "gauge1");
    return missing_gauge == i + 1 ? NULL : &gauges[i];
}
static int power_supply_get_property(struct power_supply *psy, int p,
                                     union power_supply_propval *v) {
    assert(p == POWER_SUPPLY_PROP_CAPACITY);
    if (gauge_error) return gauge_error;
    v->intval = soc[psy == &gauges[1]];
    return 0;
}
static void power_supply_put(struct power_supply *psy) { assert(psy); }
static void power_supply_changed(struct power_supply *p) { assert(p); notifications++; }
static void mutex_lock(int *p) { assert(!*p); *p = 1; }
static void mutex_unlock(int *p) { assert(*p); *p = 0; }
static void mod_delayed_work(int q, int *p, unsigned long delay) {
    (void)q; (void)p; assert(!delay);
}
static int piano_mca_pause_charging(struct piano_mca *m, unsigned g, unsigned c) {
    (void)m; assert(g == 7 && c == 8); pauses++; return pause_error;
}
'''

CASES = r'''
int main(void) {
    struct power_supply usb = {0};
    struct piano_mca m = {.charge_end=100};
    union power_supply_propval v = {.intval=80};
    soc[0]=70; soc[1]=80;
    assert(!piano_mca_limit_set(&usb, NULL, &m, 1, &v));
    assert(m.charge_end == 80 && m.charge_limit_hold && pauses == 1);
    soc[1]=76; piano_mca_charge_limit_poll(&m); assert(m.charge_limit_hold);
    soc[1]=75; piano_mca_charge_limit_poll(&m); assert(!m.charge_limit_hold);
    gauge_error=-EIO; piano_mca_charge_limit_poll(&m); assert(m.charge_limit_hold);
    gauge_error=0; piano_mca_charge_limit_poll(&m); assert(!m.charge_limit_hold);
    missing_gauge=2; piano_mca_charge_limit_poll(&m); assert(m.charge_limit_hold);
    missing_gauge=0; soc[0]=101; piano_mca_charge_limit_poll(&m); assert(m.charge_limit_hold);
    soc[0]=70; piano_mca_charge_limit_poll(&m); assert(!m.charge_limit_hold);
    m.inhibit_charge=true; assert(piano_mca_charge_stopped(&m)); m.inhibit_charge=false;
    m.skin_idle_poll_ms=10000; int before=notifications;
    assert(!piano_mca_limit_set(&usb, NULL, &m, 1, &v));
    assert(!m.skin_idle_poll_ms && notifications==before);
    v.intval=49; assert(piano_mca_limit_set(&usb, NULL, &m, 1, &v)==-EINVAL);
    v.intval=100; m.policy_suspended=true;
    assert(piano_mca_limit_set(&usb, NULL, &m, 1, &v)==-EBUSY);
    m.policy_suspended=false; m.policy_stopped=true;
    assert(piano_mca_limit_set(&usb, NULL, &m, 1, &v)==-ENODEV);
    m.policy_stopped=false; soc[0]=80; v.intval=80; pause_error=-ETIMEDOUT;
    assert(piano_mca_limit_set(&usb, NULL, &m, 1, &v)==-ETIMEDOUT && m.charge_limit_hold);
    v.intval=100; assert(!piano_mca_limit_set(&usb, NULL, &m, 1, &v) && !m.charge_limit_hold);
    return 0;
}
'''


class ChargeLimitTests(unittest.TestCase):
    def test_real_policy_with_cell_imbalance_io_errors_and_charge_feedback(self):
        cc = shutil.which('cc')
        if not cc:
            self.skipTest('C compiler unavailable')
        functions = '\n\n'.join(patched_function(name) for name in (
            'piano_mca_charge_stopped', 'piano_mca_pack_capacity',
            'piano_mca_charge_limit_poll', 'piano_mca_limit_set'))
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / 'limit.c'
            executable = Path(directory) / 'limit'
            source.write_text(PRELUDE + functions + CASES)
            subprocess.run([cc, '-std=gnu11', '-Wall', '-Wextra', '-Werror',
                            '-Wno-unused-parameter', '-fsanitize=address,undefined',
                            '-fno-omit-frame-pointer', str(source), '-o', str(executable)], check=True)
            subprocess.run([str(executable)], check=True)


if __name__ == '__main__':
    unittest.main()
