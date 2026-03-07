##############################################################
#
# AESDCHAR
#
##############################################################

AESDCHAR_VERSION = b743390a91c3dbf1d663aa67a0a4addc5abfb9cf
AESDCHAR_SITE = git@github.com:cu-ecen-aeld/assignment-9-jsnapoli1.git
AESDCHAR_SITE_METHOD = git
AESDCHAR_GIT_SUBMODULES = YES

# Build only the aesd-char-driver subdirectory as a kernel module.
AESDCHAR_MODULE_SUBDIRS = aesd-char-driver

$(eval $(kernel-module))
$(eval $(generic-package))
