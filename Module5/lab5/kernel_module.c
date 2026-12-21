#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/errno.h>
#include <linux/netlink.h>
#include <linux/skbuff.h>
#include <net/sock.h>
#include <net/net_namespace.h>

#define NETLINK_USER 31

#define REPLY_MESSAGE "Hello from kernel"
#define REPLY_SIZE (sizeof(REPLY_MESSAGE))
#define MAX_REQUEST_SIZE 1024

static struct sock *nl_sk;

static void hello_nl_recv_msg(struct sk_buff *skb) {
    struct nlmsghdr *nlh;
    struct sk_buff *skb_out;
    const char *msg = REPLY_MESSAGE;
    unsigned int payload_size;
    u32 pid;
    int res;

    if (!skb) {
        pr_err("hello: received an empty skb pointer\n");
        return;
    }

    if (skb->len < NLMSG_HDRLEN) {
        pr_err("hello: received a message shorter than the Netlink header\n");
        return;
    }

    nlh = nlmsg_hdr(skb);

    if (!nlmsg_ok(nlh, skb->len)) {
        pr_err("hello: invalid Netlink message header\n");
        return;
    }

    payload_size = nlmsg_len(nlh);

    if (payload_size == 0 || payload_size > MAX_REQUEST_SIZE) {
        pr_err("hello: invalid payload size: %u\n", payload_size);
        return;
    }

    pid = NETLINK_CB(skb).portid;

    if (pid == 0) {
        pr_err("hello: invalid sender port ID\n");
        return;
    }

    pr_info("hello: received message from port ID %u, payload size %u\n", pid, payload_size);

    pr_info("hello: request payload: %.*s\n", (int)payload_size, (char *)nlmsg_data(nlh));

    skb_out = nlmsg_new(REPLY_SIZE, GFP_KERNEL);

    if (!skb_out) {
        pr_err("hello: failed to allocate response buffer\n");
        return;
    }

    nlh = nlmsg_put(skb_out, 0, 0, NLMSG_DONE, REPLY_SIZE, 0);

    if (!nlh) {
        pr_err("hello: failed to create response Netlink header\n");
        kfree_skb(skb_out);
        return;
    }

    memcpy(nlmsg_data(nlh), msg, REPLY_SIZE);

    res = nlmsg_unicast(nl_sk, skb_out, pid);

    if (res < 0) {
        pr_err("hello: failed to send response: %d\n", res);
        return;
    }

    pr_info("hello: response sent successfully\n");
}

static struct netlink_kernel_cfg cfg = {
    .input = hello_nl_recv_msg,
};

static int __init hello_init(void) {
    pr_info("hello: initializing Netlink module\n");

    nl_sk = netlink_kernel_create(&init_net, NETLINK_USER, &cfg);

    if (!nl_sk) {
        pr_err("hello: failed to create Netlink socket\n");
        return -ENOMEM;
    }

    pr_info("hello: Netlink socket created successfully\n");

    return 0;
}

static void __exit hello_exit(void) {
    pr_info("hello: unloading Netlink module\n");

    if (nl_sk) {
        netlink_kernel_release(nl_sk);
        nl_sk = NULL;
    }

    pr_info("hello: Netlink socket released\n");
}

module_init(hello_init);
module_exit(hello_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Dmitry Batunin");
MODULE_DESCRIPTION("Netlink communication between kernel and userspace");
