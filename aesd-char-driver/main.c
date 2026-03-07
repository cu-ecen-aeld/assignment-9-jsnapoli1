/**
 * @file aesdchar.c
 * @brief Functions and data related to the AESD char driver implementation
 *
 * Based on the implementation of the "scull" device driver, found in
 * Linux Device Drivers example code.
 *
 * @author Dan Walkes
 * @date 2019-10-22
 * @copyright Copyright (c) 2019
 *
 */

#include <linux/module.h>
#include <linux/init.h>
#include <linux/printk.h>
#include <linux/types.h>
#include <linux/cdev.h>
#include <linux/fs.h> // file_operations
#include <linux/slab.h> // kmalloc, kfree
#include <linux/uaccess.h> // copy_to_user, copy_from_user
#include <linux/mutex.h>
#include "aesdchar.h"
#include "aesd_ioctl.h"
int aesd_major =   0; // use dynamic major
int aesd_minor =   0;

MODULE_AUTHOR("jsnapoli1");
MODULE_LICENSE("Dual BSD/GPL");

struct aesd_dev aesd_device;

/* Store aesd_dev pointer in filp->private_data for read/write access */
int aesd_open(struct inode *inode, struct file *filp)
{
    struct aesd_dev *dev;
    PDEBUG("open");
    dev = container_of(inode->i_cdev, struct aesd_dev, cdev);
    filp->private_data = dev;
    return 0;
}

/* No per-file cleanup needed */
int aesd_release(struct inode *inode, struct file *filp)
{
    PDEBUG("release");
    return 0;
}

/* Read from the circular buffer at the current f_pos offset */
ssize_t aesd_read(struct file *filp, char __user *buf, size_t count,
                loff_t *f_pos)
{
    struct aesd_dev *dev = filp->private_data;
    struct aesd_buffer_entry *entry;
    size_t entry_offset;
    size_t bytes_available;
    size_t bytes_to_copy;
    ssize_t retval = 0;

    PDEBUG("read %zu bytes with offset %lld", count, *f_pos);

    if (mutex_lock_interruptible(&dev->lock))
        return -ERESTARTSYS;

    entry = aesd_circular_buffer_find_entry_offset_for_fpos(&dev->buffer,
                *f_pos, &entry_offset);
    if (!entry) {
        /* No data at this offset — EOF */
        goto out;
    }

    bytes_available = entry->size - entry_offset;
    bytes_to_copy = (count < bytes_available) ? count : bytes_available;

    if (copy_to_user(buf, entry->buffptr + entry_offset, bytes_to_copy)) {
        retval = -EFAULT;
        goto out;
    }

    *f_pos += bytes_to_copy;
    retval = bytes_to_copy;

out:
    mutex_unlock(&dev->lock);
    return retval;
}

/* Write to the partial buffer; commit to circular buffer on newline */
ssize_t aesd_write(struct file *filp, const char __user *buf, size_t count,
                loff_t *f_pos)
{
    struct aesd_dev *dev = filp->private_data;
    char *new_buf;
    ssize_t retval = -ENOMEM;

    PDEBUG("write %zu bytes with offset %lld", count, *f_pos);

    if (mutex_lock_interruptible(&dev->lock))
        return -ERESTARTSYS;

    /* Grow the partial buffer to hold the incoming data */
    new_buf = krealloc(dev->partial_buf, dev->partial_len + count, GFP_KERNEL);
    if (!new_buf)
        goto out;
    dev->partial_buf = new_buf;

    if (copy_from_user(dev->partial_buf + dev->partial_len, buf, count)) {
        retval = -EFAULT;
        goto out;
    }
    dev->partial_len += count;

    /* Check if the partial buffer contains a newline — if so, commit it */
    if (dev->partial_len > 0 && dev->partial_buf[dev->partial_len - 1] == '\n') {
        struct aesd_buffer_entry new_entry;

        new_entry.buffptr = dev->partial_buf;
        new_entry.size = dev->partial_len;

        /* If buffer is full, free the entry that will be evicted */
        if (dev->buffer.full) {
            kfree(dev->buffer.entry[dev->buffer.in_offs].buffptr);
        }

        aesd_circular_buffer_add_entry(&dev->buffer, &new_entry);

        /* Ownership transferred to circular buffer; reset partial state */
        dev->partial_buf = NULL;
        dev->partial_len = 0;
    }

    retval = count;

out:
    mutex_unlock(&dev->lock);
    return retval;
}

/**
 * Pseudocode Block 2 — Compute and set file position from command index + offset
 *
 *   FUNCTION aesd_adjust_file_offset(filp, write_cmd, write_cmd_offset):
 *     GET dev from filp->private_data
 *     LOCK mutex
 *     DETERMINE num_entries currently in circular buffer:
 *       IF buffer is full: num_entries = MAX
 *       ELSE: num_entries = (in_offs - out_offs + MAX) % MAX
 *     IF write_cmd >= num_entries:
 *       RETURN -EINVAL  (command index out of range)
 *     COMPUTE actual_index = (out_offs + write_cmd) % MAX
 *       (translate zero-referenced command number to actual buffer slot)
 *     IF write_cmd_offset >= entry[actual_index].size:
 *       RETURN -EINVAL  (byte offset out of range for this command)
 *     SET new_fpos = 0
 *     FOR each entry from out_offs to the entry before actual_index:
 *       ADD entry.size to new_fpos
 *     ADD write_cmd_offset to new_fpos
 *     SET filp->f_pos = new_fpos
 *     UNLOCK mutex
 *     RETURN 0
 */
static long aesd_adjust_file_offset(struct file *filp,
                                    uint32_t write_cmd,
                                    uint32_t write_cmd_offset)
{
    struct aesd_dev *dev = filp->private_data;
    uint8_t num_entries;
    uint8_t actual_index;
    uint8_t i;
    loff_t new_fpos = 0;

    if (mutex_lock_interruptible(&dev->lock))
        return -ERESTARTSYS;

    /* Determine how many commands are currently stored */
    if (dev->buffer.full) {
        num_entries = AESDCHAR_MAX_WRITE_OPERATIONS_SUPPORTED;
    } else if (dev->buffer.in_offs == dev->buffer.out_offs) {
        /* Empty buffer — no commands to seek into */
        mutex_unlock(&dev->lock);
        return -EINVAL;
    } else {
        num_entries = (dev->buffer.in_offs - dev->buffer.out_offs
                       + AESDCHAR_MAX_WRITE_OPERATIONS_SUPPORTED)
                      % AESDCHAR_MAX_WRITE_OPERATIONS_SUPPORTED;
    }

    /* Validate write_cmd is within stored command range */
    if (write_cmd >= num_entries) {
        mutex_unlock(&dev->lock);
        return -EINVAL;
    }

    /*
     * Translate zero-referenced command index to actual buffer slot.
     * write_cmd=0 refers to the oldest stored command (at out_offs),
     * write_cmd=1 to the next, etc.  Modulo handles wraparound.
     */
    actual_index = (dev->buffer.out_offs + write_cmd)
                   % AESDCHAR_MAX_WRITE_OPERATIONS_SUPPORTED;

    /* Validate write_cmd_offset is within the target command's length */
    if (write_cmd_offset >= dev->buffer.entry[actual_index].size) {
        mutex_unlock(&dev->lock);
        return -EINVAL;
    }

    /*
     * Sum the sizes of all commands preceding the target command to
     * compute the absolute byte offset within the virtual file.
     */
    for (i = 0; i < write_cmd; i++) {
        uint8_t idx = (dev->buffer.out_offs + i)
                      % AESDCHAR_MAX_WRITE_OPERATIONS_SUPPORTED;
        new_fpos += dev->buffer.entry[idx].size;
    }
    new_fpos += write_cmd_offset;

    filp->f_pos = new_fpos;

    mutex_unlock(&dev->lock);
    return 0;
}

/**
 * Pseudocode Block 3 — ioctl dispatch for AESDCHAR_IOCSEEKTO
 *
 *   FUNCTION aesd_unlocked_ioctl(filp, cmd, arg):
 *     IF ioctl magic doesn't match AESD_IOC_MAGIC:
 *       RETURN -ENOTTY  (wrong device type)
 *     IF ioctl ordinal > AESDCHAR_IOC_MAXNR:
 *       RETURN -ENOTTY  (unknown command)
 *     SWITCH on cmd:
 *       CASE AESDCHAR_IOCSEEKTO:
 *         COPY struct aesd_seekto from userspace pointer arg
 *         IF copy fails: RETURN -EFAULT
 *         CALL aesd_adjust_file_offset(filp, seekto.write_cmd, seekto.write_cmd_offset)
 *         RETURN result
 *       DEFAULT:
 *         RETURN -ENOTTY
 */
static long aesd_unlocked_ioctl(struct file *filp, unsigned int cmd,
                                unsigned long arg)
{
    struct aesd_seekto seekto;

    /*
     * Standard ioctl validation: check magic number and command ordinal.
     * _IOC_TYPE extracts the magic byte, _IOC_NR extracts the ordinal.
     * Returning -ENOTTY ("inappropriate ioctl for device") is the Linux
     * convention for unrecognized commands.
     */
    if (_IOC_TYPE(cmd) != AESD_IOC_MAGIC)
        return -ENOTTY;
    if (_IOC_NR(cmd) > AESDCHAR_IOC_MAXNR)
        return -ENOTTY;

    switch (cmd) {
    case AESDCHAR_IOCSEEKTO:
        /*
         * copy_from_user returns the number of bytes that could NOT
         * be copied.  A nonzero return means the userspace pointer
         * was invalid or inaccessible.
         */
        if (copy_from_user(&seekto, (const void __user *)arg,
                           sizeof(seekto)))
            return -EFAULT;

        return aesd_adjust_file_offset(filp,
                                       seekto.write_cmd,
                                       seekto.write_cmd_offset);

    default:
        return -ENOTTY;
    }
}

/**
 * Pseudocode Block 4 — llseek support for SEEK_SET/SEEK_CUR/SEEK_END
 *
 *   FUNCTION aesd_llseek(filp, offset, whence):
 *     GET dev from filp->private_data
 *     LOCK mutex
 *     COMPUTE total_size = sum of all entry sizes in circular buffer
 *     CALL fixed_size_llseek(filp, offset, whence, total_size)
 *       (kernel helper that handles SEEK_SET, SEEK_CUR, SEEK_END
 *        with bounds checking against the given total size)
 *     UNLOCK mutex
 *     RETURN result from fixed_size_llseek
 */
static loff_t aesd_llseek(struct file *filp, loff_t offset, int whence)
{
    struct aesd_dev *dev = filp->private_data;
    loff_t total_size = 0;
    loff_t retval;
    uint8_t index;
    struct aesd_buffer_entry *entry;

    if (mutex_lock_interruptible(&dev->lock))
        return -ERESTARTSYS;

    /* Sum all stored entry sizes to get the virtual file's total length */
    AESD_CIRCULAR_BUFFER_FOREACH(entry, &dev->buffer, index) {
        if (entry->buffptr)
            total_size += entry->size;
    }

    /*
     * fixed_size_llseek is a kernel helper for devices with a known
     * fixed size.  It validates the resulting offset against [0, total_size]
     * and handles SEEK_SET, SEEK_CUR, and SEEK_END.  Returns the new
     * position on success or a negative error code.
     */
    retval = fixed_size_llseek(filp, offset, whence, total_size);

    mutex_unlock(&dev->lock);
    return retval;
}

struct file_operations aesd_fops = {
    .owner =            THIS_MODULE,
    .read =             aesd_read,
    .write =            aesd_write,
    .open =             aesd_open,
    .release =          aesd_release,
    .llseek =           aesd_llseek,
    .unlocked_ioctl =   aesd_unlocked_ioctl,
};

static int aesd_setup_cdev(struct aesd_dev *dev)
{
    int err, devno = MKDEV(aesd_major, aesd_minor);

    cdev_init(&dev->cdev, &aesd_fops);
    dev->cdev.owner = THIS_MODULE;
    dev->cdev.ops = &aesd_fops;
    err = cdev_add (&dev->cdev, devno, 1);
    if (err) {
        printk(KERN_ERR "Error %d adding aesd cdev", err);
    }
    return err;
}

int aesd_init_module(void)
{
    dev_t dev = 0;
    int result;
    result = alloc_chrdev_region(&dev, aesd_minor, 1,
            "aesdchar");
    aesd_major = MAJOR(dev);
    if (result < 0) {
        printk(KERN_WARNING "Can't get major %d\n", aesd_major);
        return result;
    }
    memset(&aesd_device, 0, sizeof(struct aesd_dev));

    /* Initialize circular buffer, mutex, and partial write state */
    aesd_circular_buffer_init(&aesd_device.buffer);
    mutex_init(&aesd_device.lock);

    result = aesd_setup_cdev(&aesd_device);

    if (result) {
        unregister_chrdev_region(dev, 1);
    }
    return result;
}

void aesd_cleanup_module(void)
{
    uint8_t index;
    struct aesd_buffer_entry *entry;
    dev_t devno = MKDEV(aesd_major, aesd_minor);

    cdev_del(&aesd_device.cdev);

    /* Free all entries in the circular buffer */
    AESD_CIRCULAR_BUFFER_FOREACH(entry, &aesd_device.buffer, index) {
        if (entry->buffptr)
            kfree(entry->buffptr);
    }

    /* Free any pending partial write */
    kfree(aesd_device.partial_buf);

    unregister_chrdev_region(devno, 1);
}

module_init(aesd_init_module);
module_exit(aesd_cleanup_module);
