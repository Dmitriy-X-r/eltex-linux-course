#include <linux/module.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/jiffies.h>
#include <linux/timer.h>
#include <linux/kobject.h>
#include <linux/sysfs.h>
#include <linux/kstrtox.h>
#include <linux/tty.h>
#include <linux/tty_driver.h>
#include <linux/kd.h>
#include <linux/vt.h>
#include <linux/console_struct.h>
#include <linux/vt_kern.h>

#define MODULE_NAME       "kbleds"
#define SYSFS_DIR_NAME    "systest"
#define SYSFS_ATTR_NAME   test

#define BLINK_DELAY       (HZ / 5)
#define LED_MASK_ALL      0x07
#define RESTORE_LEDS      0xFF

MODULE_DESCRIPTION("Keyboard LED control using ioctl and sysfs");
MODULE_AUTHOR("Dmitry Batunin");
MODULE_LICENSE("GPL");

static struct timer_list my_timer;
static struct kobject *example_kobject;

static struct tty_driver *my_driver;
static struct tty_struct *my_tty;

static unsigned int led_mask = LED_MASK_ALL;

static bool blink_state = true;


static int set_keyboard_leds(unsigned int value) {
    if (!my_tty || !my_driver || !my_driver->ops || !my_driver->ops->ioctl)
        return -ENODEV;

    return my_driver->ops->ioctl(my_tty, KDSETLED, value);
}

static void my_timer_func(struct timer_list *ptr) {
    unsigned int mask;
    unsigned int value;

    (void)ptr;

    mask = READ_ONCE(led_mask);

    if (mask == 0) {
        value = 0;
    } else {
        bool state = READ_ONCE(blink_state);

        value = state ? mask : 0;
        WRITE_ONCE(blink_state, !state);
    }

    if (set_keyboard_leds(value) < 0)
        pr_warn_ratelimited(MODULE_NAME ": failed to set keyboard leds\n");

    mod_timer(&my_timer, jiffies + BLINK_DELAY);
}

static ssize_t test_show(struct kobject *kobj, struct kobj_attribute *attr, char *buf) {
    (void)kobj;
    (void)attr;

    return sysfs_emit(buf, "%u\n", READ_ONCE(led_mask));
}

static ssize_t test_store(struct kobject *kobj, struct kobj_attribute *attr, const char *buf, size_t count) {
    unsigned int value;
    int error;

    (void)kobj;
    (void)attr;

    error = kstrtouint(buf, 10, &value);
    if (error)
        return error;

    if (value > LED_MASK_ALL)
        return -EINVAL;

    WRITE_ONCE(led_mask, value);
    WRITE_ONCE(blink_state, true);

    mod_timer(&my_timer, jiffies + 1);

    return count;
}

static struct kobj_attribute test_attribute = __ATTR(SYSFS_ATTR_NAME, 0660, test_show, test_store);

static int __init kbleds_init(void) {
    int error;

    pr_info(MODULE_NAME ": loading\n");

    if (fg_console < 0 || fg_console >= MAX_NR_CONSOLES) {
        pr_err(MODULE_NAME ": invalid foreground console\n");
        return -ENODEV;
    }

    if (!vc_cons[fg_console].d) {
        pr_err(MODULE_NAME ": foreground console is unavailable\n");
        return -ENODEV;
    }

    my_tty = vc_cons[fg_console].d->port.tty;
    if (!my_tty || !my_tty->driver) {
        pr_err(MODULE_NAME ": console TTY is unavailable\n");
        return -ENODEV;
    }

    my_driver = my_tty->driver;
    if (!my_driver->ops || !my_driver->ops->ioctl) {
        pr_err(MODULE_NAME ": TTY ioctl handler is unavailable\n");
        return -ENODEV;
    }

    timer_setup(&my_timer, my_timer_func, 0);

    example_kobject = kobject_create_and_add(SYSFS_DIR_NAME,
                                              kernel_kobj);
    if (!example_kobject) {
        pr_err(MODULE_NAME ": failed to create sysfs directory\n");
        return -ENOMEM;
    }

    error = sysfs_create_file(example_kobject,
                              &test_attribute.attr);
    if (error) {
        pr_err(MODULE_NAME ": failed to create sysfs attribute\n");
        kobject_put(example_kobject);
        example_kobject = NULL;
        return error;
    }

    error = set_keyboard_leds(READ_ONCE(led_mask));
    if (error < 0) {
        pr_err(MODULE_NAME ": initial LED command failed: %d\n",
               error);
        sysfs_remove_file(example_kobject, &test_attribute.attr);
        kobject_put(example_kobject);
        example_kobject = NULL;
        return error;
    }

    mod_timer(&my_timer, jiffies + BLINK_DELAY);

    pr_info(MODULE_NAME ": loaded; sysfs mask is available\n");

    return 0;
}

static void __exit kbleds_cleanup(void) {
    timer_delete_sync(&my_timer);

    if (set_keyboard_leds(RESTORE_LEDS) < 0)
        pr_warn(MODULE_NAME ": failed to restore keyboard LEDs\n");

    if (example_kobject) {
        sysfs_remove_file(example_kobject, &test_attribute.attr);
        kobject_put(example_kobject);
        example_kobject = NULL;
    }

    pr_info(MODULE_NAME ": unloaded\n");
}

module_init(kbleds_init);
module_exit(kbleds_cleanup);
