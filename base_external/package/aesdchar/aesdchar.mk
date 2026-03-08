##############################################################
#
# AESDCHAR
#
##############################################################

AESDCHAR_VERSION = 1f2c1ed032762f06bac5be8b10170699b8dd9ae3
AESDCHAR_SITE = git@github.com:cu-ecen-aeld/assignment-9-jsnapoli1.git
AESDCHAR_SITE_METHOD = git
AESDCHAR_GIT_SUBMODULES = YES

# Build only the aesd-char-driver subdirectory as a kernel module.
AESDCHAR_MODULE_SUBDIRS = aesd-char-driver

# Also cross-compile the aesdsocket server from this repo, which includes
# AESDCHAR_IOCSEEKTO ioctl handling not present in the aesd-assignments copy.
define AESDCHAR_BUILD_CMDS
	$(MAKE) $(TARGET_CONFIGURE_OPTS) -C $(@D)/server all
endef

define AESDCHAR_INSTALL_TARGET_CMDS
	$(INSTALL) -d $(TARGET_DIR)/usr/bin
	$(INSTALL) -m 0755 $(@D)/server/aesdsocket $(TARGET_DIR)/usr/bin/aesdsocket
endef

$(eval $(kernel-module))
$(eval $(generic-package))
