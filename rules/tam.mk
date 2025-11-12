# tam package

TAM = tam_1.0.0_$(CONFIGURED_ARCH).deb
TAM_DBG = tam-dbg_1.0.0_$(CONFIGURED_ARCH).deb


$(TAM)_SRC_PATH = $(SRC_PATH)/tam
$(TAM)_DEPENDS += $(LIBSWSSCOMMON_DEV)

$(TAM)_RDEPENDS += $(LIBSWSSCOMMON) $(PYTHON3_SWSSCOMMON)
SONIC_DPKG_DEBS += $(TAM)

$(TAM_DBG)_DEPENDS += $(TAM)
$(TAM_DBG)_RDEPENDS += $(TAM)
$(eval $(call add_derived_package,$(TAM),$(TAM_DBG)))

# The .c, .cpp, .h & .hpp files under src/{$DBG_SRC_ARCHIVE list}
# are archived into debug one image to facilitate debugging.
#
#DBG_SRC_ARCHIVE += sonic-swss


