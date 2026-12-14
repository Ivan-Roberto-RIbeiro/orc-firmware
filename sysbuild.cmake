# Keep application profile support in sync with the Sysbuild selection.
# ipc_radio remains shared by both runtime profiles.
if(SB_CONFIG_ORC_MULTIMODE)
  set_config_bool(${DEFAULT_IMAGE} CONFIG_ORC_MULTIMODE y)
else()
  set_config_bool(${DEFAULT_IMAGE} CONFIG_ORC_MULTIMODE n)
endif()
