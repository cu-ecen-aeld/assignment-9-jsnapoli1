# Assignment 9 Implementation Plan

## Objective
Add ioctl seek support (`AESDCHAR_IOCSEEKTO`) to the AESD character driver and extend the `aesdsocket` server to handle ioctl-based seek commands received over the socket interface.

## Step-by-step Plan

### 1) Create aesd_ioctl.h header
**Pseudocode Block 1**
```text
DEFINE ioctl magic number (unique per-driver identifier)
DEFINE struct aesd_seekto:
  write_cmd     — zero-referenced index into the circular buffer's stored commands
  write_cmd_offset — zero-referenced byte offset within that command
DEFINE AESDCHAR_IOCSEEKTO ioctl command number using _IOW macro
```

Implementation approach:
- Use Linux `_IOW()` macro to define a write-direction ioctl that passes a `struct aesd_seekto` from userspace to kernel.
- Magic number `0x16` matches the course convention.
- Header must be usable from both kernel space and userspace (for the socket server).

### 2) Implement aesd_ioctl in the char driver (main.c)
**Pseudocode Block 2**
```text
FUNCTION aesd_adjust_file_offset(dev, write_cmd, write_cmd_offset):
  LOCK mutex
  DETERMINE number of entries currently in circular buffer
  IF write_cmd >= num_entries OR write_cmd_offset >= entry[write_cmd].size:
    UNLOCK mutex, RETURN -EINVAL
  COMPUTE new f_pos by summing sizes of all entries before write_cmd
  ADD write_cmd_offset to f_pos
  SET filp->f_pos to computed value
  UNLOCK mutex
  RETURN 0
```

**Pseudocode Block 3**
```text
FUNCTION aesd_unlocked_ioctl(filp, cmd, arg):
  IF cmd != AESDCHAR_IOCSEEKTO:
    RETURN -ENOTTY
  COPY struct aesd_seekto from userspace arg pointer
  CALL aesd_adjust_file_offset(dev, seekto.write_cmd, seekto.write_cmd_offset)
  RETURN result
REGISTER .unlocked_ioctl in file_operations
```

Implementation approach:
- Use `copy_from_user()` to safely read the ioctl argument from userspace.
- Walk the circular buffer from `out_offs` to compute the absolute byte offset.
- Translation of the zero-referenced command index accounts for the circular buffer's current `out_offs` position.
- Validate both parameters before modifying `f_pos` to avoid undefined state.

### 3) Implement llseek in the char driver
**Pseudocode Block 4**
```text
FUNCTION aesd_llseek(filp, offset, whence):
  LOCK mutex
  COMPUTE total_size by summing all entry sizes in circular buffer
  CALL fixed_size_llseek(filp, offset, whence, total_size)
  UNLOCK mutex
  RETURN result
REGISTER .llseek in file_operations
```

Implementation approach:
- `fixed_size_llseek()` handles SEEK_SET, SEEK_CUR, SEEK_END with bounds checking.
- Total size must be computed dynamically since the circular buffer contents change.

### 4) Add AESDCHAR_IOCSEEKTO handling in aesdsocket server
**Pseudocode Block 5**
```text
WHEN a complete line is received over the socket:
  IF line starts with "AESDCHAR_IOCSEEKTO:":
    PARSE X,Y values from the command string
    OPEN /dev/aesdchar for read+write
    CONSTRUCT struct aesd_seekto with write_cmd=X, write_cmd_offset=Y
    CALL ioctl(fd, AESDCHAR_IOCSEEKTO, &seekto)
    DO NOT write this command string to the device
    READ from the SAME fd (which now has updated file offset) and send to client
    CLOSE fd
  ELSE:
    (existing behavior: write line to device, read all content back)
```

Implementation approach:
- Parse using `sscanf()` after confirming the prefix match with `strncmp()`.
- The key requirement is using the same file descriptor for both the ioctl and the subsequent read, so the seek position set by the ioctl is honored.
- Refactor `send_file_contents()` to accept an already-open fd instead of opening a new one internally.

### 5) Update Buildroot init scripts and module loading
**Pseudocode Block 6**
```text
IN S98lddmodules init script:
  ADD load_aesdchar function:
    insmod aesdchar.ko
    READ major number from /proc/devices
    CREATE /dev/aesdchar device node
  ADD unload_aesdchar function:
    rmmod aesdchar
    REMOVE /dev/aesdchar device node
  CALL load_aesdchar in start case
  CALL unload_aesdchar in stop case
```

### 6) Update Buildroot package to build aesd-char-driver module
**Pseudocode Block 7**
```text
IN ldd.mk:
  ADD aesd-char-driver to LDD_MODULE_SUBDIRS
```

Implementation approach:
- The aesd char driver builds as a kernel module using the same infrastructure as scull/misc-modules.

### 7) Documentation and review
**Pseudocode Block 8**
```text
CREATE code-review-assignment9.md
  FOR each pseudocode block:
    INCLUDE pseudocode
    EXPLAIN rationale, syntax, flags, and architectural decisions
UPDATE README with assignment 9 summary and git hash log
```

## Validation Plan
- Verify ioctl header compiles in both kernel and userspace contexts.
- Verify driver module builds without warnings against target kernel.
- Verify socket server correctly parses `AESDCHAR_IOCSEEKTO:X,Y` commands.
- Verify invalid command/offset values return appropriate errors.
