
#include <linux/errno.h>
#include <linux/fs.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/proc_fs.h>
#include <linux/slab.h>
#include <linux/uaccess.h>

#define PROC_ENTRY_NAME "eltex_proc"
#define MAX_MESSAGE_SIZE 4096
#define PROC_ENTRY_MODE 0600

static struct proc_dir_entry *proc_entry;
static char *message;
static size_t message_size;
static DEFINE_MUTEX(message_mutex);

static ssize_t proc_read(struct file *file, char __user *buffer, size_t count, loff_t *position) {
    ssize_t result;

    if (count == 0)
        return 0;

    if (mutex_lock_interruptible(&message_mutex))
        return -ERESTARTSYS;

    result = simple_read_from_buffer(buffer, count, position, message, message_size);

    mutex_unlock(&message_mutex);

    return result;
}

static ssize_t proc_write(struct file *file, const char __user *buffer, size_t count, loff_t *position) {
    char *new_message;
    char *old_message;

    if (count == 0)
        return 0;

    if (count > MAX_MESSAGE_SIZE)
        return -EMSGSIZE;

    new_message = kmalloc(count, GFP_KERNEL);
    if (!new_message)
        return -ENOMEM;

    if (copy_from_user(new_message, buffer, count) != 0) {
        kfree(new_message);
        return -EFAULT;
    }

    if (mutex_lock_interruptible(&message_mutex)) {
        kfree(new_message);
        return -ERESTARTSYS;
    }

    old_message = message;
    message = new_message;
    message_size = count;

    mutex_unlock(&message_mutex);

    kfree(old_message);

    return count;
}

static const struct proc_ops proc_file_operations = {
    .proc_read = proc_read,
    .proc_write = proc_write,
};

static int __init proc_module_init(void) {
    proc_entry = proc_create(PROC_ENTRY_NAME, PROC_ENTRY_MODE, NULL, &proc_file_operations);

    if (!proc_entry) {
        pr_err("eltex_proc: failed to create /proc/%s\n",
               PROC_ENTRY_NAME);
        return -ENOMEM;
    }

    pr_info("eltex_proc: /proc/%s created\n", PROC_ENTRY_NAME);

    return 0;
}

static void __exit proc_module_exit(void) {
    proc_remove(proc_entry);
    proc_entry = NULL;

    mutex_lock(&message_mutex);

    kfree(message);
    message = NULL;
    message_size = 0;

    mutex_unlock(&message_mutex);

    pr_info("eltex_proc: module unloaded\n");
}

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Dmitry Batunin");
MODULE_DESCRIPTION("A /proc interface for userspace message exchange");

module_init(proc_module_init);
module_exit(proc_module_exit);
