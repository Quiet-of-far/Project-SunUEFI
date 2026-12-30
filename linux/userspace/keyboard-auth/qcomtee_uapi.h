// SPDX-License-Identifier: BSD-3-Clause
#ifndef PIANO_QCOMTEE_UAPI_H
#define PIANO_QCOMTEE_UAPI_H

#include <linux/tee.h>
#include <sys/ioctl.h>

/* Fallback definitions if building against older kernel headers.
 * Values must match upstream Linux include/uapi/linux/tee.h.
 */
#ifndef TEE_IMPL_ID_QTEE
#define TEE_IMPL_ID_QTEE 4
#endif
#ifndef TEE_GEN_CAP_OBJREF
#define TEE_GEN_CAP_OBJREF (1 << 4)
#endif
#ifndef TEE_OBJREF_NULL
#define TEE_OBJREF_NULL ((__u64)(-1))
#endif
#ifndef TEE_IOCTL_PARAM_ATTR_TYPE_UBUF_INPUT
#define TEE_IOCTL_PARAM_ATTR_TYPE_UBUF_INPUT 8
#define TEE_IOCTL_PARAM_ATTR_TYPE_UBUF_OUTPUT 9
#define TEE_IOCTL_PARAM_ATTR_TYPE_UBUF_INOUT 10
#endif
#ifndef TEE_IOCTL_PARAM_ATTR_TYPE_OBJREF_INPUT
#define TEE_IOCTL_PARAM_ATTR_TYPE_OBJREF_INPUT 11
#define TEE_IOCTL_PARAM_ATTR_TYPE_OBJREF_OUTPUT 12
#define TEE_IOCTL_PARAM_ATTR_TYPE_OBJREF_INOUT 13
#endif
#ifndef TEE_IOC_OBJECT_INVOKE
struct tee_ioctl_object_invoke_arg {
	__u64 id;
	__u32 op;
	__u32 ret;
	__u32 num_params;
	__u32 reserved;
	struct tee_ioctl_param params[];
};
#define TEE_IOC_OBJECT_INVOKE _IOR(TEE_IOC_MAGIC, TEE_IOC_BASE + 10, struct tee_ioctl_buf_data)
#endif

#endif /* PIANO_QCOMTEE_UAPI_H */
