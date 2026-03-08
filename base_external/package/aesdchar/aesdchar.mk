##############################################################
#
# AESDCHAR
#
##############################################################

AESDCHAR_VERSION = 077aea57edb53fb5c61904bb45721718da2d8e91
AESDCHAR_SITE = git@github.com:cu-ecen-aeld/assignment-9-jsnapoli1.git
AESDCHAR_SITE_METHOD = git
AESDCHAR_GIT_SUBMODULES = YES

# Build only the aesd-char-driver subdirectory as a kernel module.
AESDCHAR_MODULE_SUBDIRS = aesd-char-driver

$(eval $(kernel-module))
$(eval $(generic-package))
