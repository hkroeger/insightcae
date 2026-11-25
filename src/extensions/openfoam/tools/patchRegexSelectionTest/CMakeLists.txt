
set(SRC patchRegexSelectionTest.C)
set(OF_VERSIONS OF22eng OF23x OFdev OFplus OFesi1806 OFesi2112 OFesi2506 OFesi2606)
setup_exe_target_OF(patchRegexSelectionTest "${SRC}" "" "" "" "uniof" "")
