#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/netfilter.h>
#include <linux/netfilter_ipv4.h>
#include <linux/skbuff.h>
#include <linux/ip.h>
#include <linux/inet.h>
#include <linux/proc_fs.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/net.h>
#include <linux/errno.h>
#include <linux/string.h>
#include <linux/fs.h>
#include <net/net_namespace.h>

#define PROC_NAME "ip_blacklist"
#define MAX_BLACKLIST_ENTRIES 64
#define INPUT_BUFFER_SIZE 64
#define OUTPUT_BUFFER_SIZE (MAX_BLACKLIST_ENTRIES * 16 + 128)

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Dmitry Batunin");
MODULE_DESCRIPTION("blacklist");

static __be32 blacklist[MAX_BLACKLIST_ENTRIES];
static unsigned int blacklist_count;
static DEFINE_SPINLOCK(blacklist_lock);

static struct nf_hook_ops nf_ops;
static struct proc_dir_entry *proc_entry;

static bool is_blacklisted(__be32 address) {
    unsigned int i;
    bool found = false;

    spin_lock_bh(&blacklist_lock);

    for (i = 0; i < blacklist_count; i++) {
        if (blacklist[i] == address) {
            found = true;
            break;
        }
    }

    spin_unlock_bh(&blacklist_lock);

    return found;
}

static unsigned int blacklist_hook(void *priv, struct sk_buff *skb, const struct nf_hook_state *state) {
    struct iphdr ip_header_buffer;
    const struct iphdr *ip_header;

    (void)priv;
    (void)state;

    if (!skb)
        return NF_ACCEPT;

    ip_header = skb_header_pointer(
        skb,
        skb_network_offset(skb),
        sizeof(ip_header_buffer),
        &ip_header_buffer
    );

    if (!ip_header)
        return NF_ACCEPT;

    if (ip_header->version != 4 ||
        ip_header->ihl < 5)
        return NF_ACCEPT;

    if (is_blacklisted(ip_header->daddr)) {
        pr_info_ratelimited(
            "ip_blacklist: blocked outgoing packet to %pI4\n",
            &ip_header->daddr
        );

        return NF_DROP;
    }

    return NF_ACCEPT;
}


static ssize_t blacklist_read(struct file *file, char __user *user_buffer, size_t count, loff_t *position) {
    __be32 snapshot[MAX_BLACKLIST_ENTRIES];
    char *output;
    unsigned int snapshot_count;
    unsigned int i;
    size_t length = 0;
    ssize_t result;

    (void)file;

    output = kmalloc(OUTPUT_BUFFER_SIZE, GFP_KERNEL);
    if (!output)
        return -ENOMEM;

    spin_lock_bh(&blacklist_lock);

    snapshot_count = blacklist_count;

    for (i = 0; i < snapshot_count; i++)
        snapshot[i] = blacklist[i];

    spin_unlock_bh(&blacklist_lock);

    length += scnprintf(
        output + length,
        OUTPUT_BUFFER_SIZE - length,
        "Blocked IPv4 addresses (%u):\n",
        snapshot_count
    );

    for (i = 0; i < snapshot_count; i++) {
        length += scnprintf(
            output + length,
            OUTPUT_BUFFER_SIZE - length,
            "%pI4\n",
            &snapshot[i]
        );
    }

    result = simple_read_from_buffer(
        user_buffer, count, position, output, length
    );

    kfree(output);

    return result;
}

static ssize_t blacklist_write(struct file *file, const char __user *user_buffer, size_t count, loff_t *position) {
    char *buffer;
    char *input;
    char command[8];
    char address_string[16];
    char extra;
    __be32 address;
    unsigned int i;
    int parsed;
    ssize_t result;

    (void)file;
    (void)position;

    if (count == 0 || count >= INPUT_BUFFER_SIZE)
        return -EINVAL;

    buffer = memdup_user_nul(user_buffer, count);
    if (IS_ERR(buffer))
        return PTR_ERR(buffer);

    input = strim(buffer);

    parsed = sscanf(
        input, "%7s %15s %c",
        command, address_string, &extra
    );

    if (parsed != 2) {
        result = -EINVAL;
        goto out;
    }

    if (!in4_pton(address_string, -1, (u8 *)&address, '\0', NULL)) {
        result = -EINVAL;
        goto out;
    }

    if (strcmp(command, "add") == 0) {
        spin_lock_bh(&blacklist_lock);

        for (i = 0; i < blacklist_count; i++) {
            if (blacklist[i] == address) {
                spin_unlock_bh(&blacklist_lock);
                result = -EEXIST;
                goto out;
            }
        }

        if (blacklist_count >= MAX_BLACKLIST_ENTRIES) {
            spin_unlock_bh(&blacklist_lock);
            result = -ENOSPC;
            goto out;
        }

        blacklist[blacklist_count++] = address;

        spin_unlock_bh(&blacklist_lock);

        pr_info("ip_blacklist: added %pI4\n", &address);
        result = count;

    } else if (strcmp(command, "del") == 0) {
        spin_lock_bh(&blacklist_lock);

        for (i = 0; i < blacklist_count; i++) {
            if (blacklist[i] == address)
                break;
        }

        if (i == blacklist_count) {
            spin_unlock_bh(&blacklist_lock);
            result = -ENOENT;
            goto out;
        }

        for (; i + 1 < blacklist_count; i++)
            blacklist[i] = blacklist[i + 1];

        blacklist_count--;

        spin_unlock_bh(&blacklist_lock);

        pr_info("ip_blacklist: removed %pI4\n", &address);
        result = count;

    } else {
        result = -EINVAL;
    }

out:
    kfree(buffer);
    return result;
}

static const struct proc_ops blacklist_proc_ops = {
    .proc_read = blacklist_read,
    .proc_write = blacklist_write,
    .proc_lseek = default_llseek,
};

static int __init blacklist_init(void) {
    int result;

    proc_entry = proc_create(
        PROC_NAME,
        0644,
        NULL,
        &blacklist_proc_ops
    );

    if (!proc_entry) {
        pr_err("ip_blacklist: failed to create /proc/%s\n",
               PROC_NAME);
        return -ENOMEM;
    }

    nf_ops.hook = blacklist_hook;
    nf_ops.pf = PF_INET;
    nf_ops.hooknum = NF_INET_LOCAL_OUT;
    nf_ops.priority = NF_IP_PRI_FIRST;

    result = nf_register_net_hook(&init_net, &nf_ops);

    if (result < 0) {
        proc_remove(proc_entry);
        proc_entry = NULL;

        pr_err("ip_blacklist: failed to register Netfilter hook: %d\n",
               result);
        return result;
    }

    pr_info("ip_blacklist: module loaded\n");
    return 0;
}

static void __exit blacklist_exit(void) {
    nf_unregister_net_hook(&init_net, &nf_ops);

    if (proc_entry)
        proc_remove(proc_entry);

    pr_info("ip_blacklist: module unloaded\n");
}

module_init(blacklist_init);
module_exit(blacklist_exit);
