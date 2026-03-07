##############################################################
#
# LDD
#
##############################################################

LDD_VERSION = 5c3cae6ddc96b8645dfa6f6bc4ddbba08aae8789
LDD_SITE = https://github.com/cu-ecen-aeld/ldd3.git
LDD_SITE_METHOD = git
LDD_GIT_SUBMODULES = YES

# Pseudocode Block 7 — Include aesd-char-driver in kernel module build
#
#   ADD aesd-char-driver to the list of subdirectories that Buildroot's
#   kernel-module infrastructure will build.  This causes 'make modules'
#   to descend into aesd-char-driver/ alongside misc-modules/ and scull/.
LDD_MODULE_SUBDIRS = misc-modules
LDD_MODULE_SUBDIRS += scull
LDD_MODULE_SUBDIRS += aesd-char-driver

$(eval $(kernel-module))
$(eval $(generic-package))
