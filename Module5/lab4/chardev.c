#include <linux/atomic.h>
#include <linux/device.h>
#include <linux/errno.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/string.h>

static int device_open(struct inode *inode, struct file *file);
static int device_release(struct inode *inode, struct file *file);

static ssize_t device_read(struct file *file, char __user *buffer, size_t length, loff_t *offset);

static ssize_t device_write(struct file *file, const char __user *buffer, size_t length, loff_t *offset);

#define DEVICE_NAME "chardev"
#define BUF_LEN 256

#define CDEV_NOT_USED 0
#define CDEV_EXCLUSIVE_OPEN 1

static int major;
static struct class *cls;
static struct device *device;

static char msg[BUF_LEN];
static size_t msg_len;

static atomic_t already_open = ATOMIC_INIT(CDEV_NOT_USED);
static DEFINE_MUTEX(msg_mutex);

static const struct file_operations chardev_fops = {
    .owner = THIS_MODULE,
    .open = device_open,
    .read = device_read,
    .write = device_write,
    .release = device_release,
};

static int __init chardev_init(void) {
    major = register_chrdev(0, DEVICE_NAME, &chardev_fops);

    if (major < 0) {
        pr_err("chardev: failed to register device: %d\n", major);
        return major;
    }

    cls = class_create(DEVICE_NAME);
    if (IS_ERR(cls)) {
        int ret = PTR_ERR(cls);

        unregister_chrdev(major, DEVICE_NAME);
        pr_err("chardev: failed to create device class: %d\n", ret);
        return ret;
    }

    device = device_create(cls, NULL, MKDEV(major, 0), NULL, DEVICE_NAME);
    if (IS_ERR(device)) {
        int ret = PTR_ERR(device);

        class_destroy(cls);
        unregister_chrdev(major, DEVICE_NAME);
        pr_err("chardev: failed to create device: %d\n", ret);
        return ret;
    }

    mutex_lock(&msg_mutex);
    memset(msg, 0, sizeof(msg));
    msg_len = 0;
    mutex_unlock(&msg_mutex);

    pr_info("chardev: registered with major number %d\n", major);
    pr_info("chardev: device created at /dev/%s\n", DEVICE_NAME);

    return 0;
}

static void __exit chardev_exit(void) {
    device_destroy(cls, MKDEV(major, 0));
    class_destroy(cls);
    unregister_chrdev(major, DEVICE_NAME);

    pr_info("chardev: device unregistered\n");
}

static int device_open(struct inode *inode, struct file *file) {
    (void)inode;
    (void)file;

    if (atomic_cmpxchg(&already_open, CDEV_NOT_USED, CDEV_EXCLUSIVE_OPEN) != CDEV_NOT_USED) {
        return -EBUSY;
    }

    pr_info("chardev: device opened\n");
    return 0;
}

static int device_release(struct inode *inode, struct file *file) {
    (void)inode;
    (void)file;

    atomic_set(&already_open, CDEV_NOT_USED);

    pr_info("chardev: device closed\n");
    return 0;
}

static ssize_t device_read(struct file *file, char __user *buffer, size_t length, loff_t *offset) {
    size_t bytes_to_read;

    (void)file;

    if (length == 0) {
        return 0;
    }

    if (*offset < 0) {
        return -EINVAL;
    }

    mutex_lock(&msg_mutex);

    if ((size_t)*offset >= msg_len) {
        mutex_unlock(&msg_mutex);
        return 0;
    }

    bytes_to_read = min(length, msg_len - (size_t)*offset);

    if (copy_to_user(buffer, msg + (size_t)*offset, bytes_to_read)) {
        mutex_unlock(&msg_mutex);
        return -EFAULT;
    }

    *offset += bytes_to_read;

    mutex_unlock(&msg_mutex);

    return bytes_to_read;
}

static ssize_t device_write(struct file *file, const char __user *buffer, size_t length, loff_t *offset) {
    char new_msg[BUF_LEN];

    (void)file;
    (void)offset;

    if (length == 0) {
        return 0;
    }

    if (length >= BUF_LEN) {
        return -EMSGSIZE;
    }

    if (copy_from_user(new_msg, buffer, length)) {
        return -EFAULT;
    }

    new_msg[length] = '\0';

    mutex_lock(&msg_mutex);

    memcpy(msg, new_msg, length + 1);
    msg_len = length;

    mutex_unlock(&msg_mutex);

    pr_info("chardev: stored %zu bytes\n", length);

    return length;
}

module_init(chardev_init);
module_exit(chardev_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Dmitry Batunin");
MODULE_DESCRIPTION("Character device");