zephyr_include_directories(include)

if(CONFIG_ZMK_BEHAVIOR_OOWOLF_LAMP)
  target_sources(app PRIVATE src/behavior_lamp.c)
endif()

if(CONFIG_ZMK_OOWOLF_LAMP)
  # The lamp shares the BLE radio. Three call sites in ZMK and the Zephyr BLE
  # controller are added at build time by scripts/oowolf_patch.py. Stop early
  # with a clear message when they are missing.
  set(_oowolf_hooks
    ${ZEPHYR_BASE}/subsys/bluetooth/controller/ll_sw/nordic/lll/lll.c
    ${ZEPHYR_BASE}/subsys/bluetooth/controller/ll_sw/ull_conn.c
    ${APPLICATION_SOURCE_DIR}/src/split/peripheral.c)
  foreach(f ${_oowolf_hooks})
    if(NOT EXISTS ${f})
      message(FATAL_ERROR "zmk-oowolf-lamp: ${f} not found")
    endif()
    file(READ ${f} _text)
    string(FIND "${_text}" "ZMK_OOWOLF_LAMP_HOOK" _pos)
    if(_pos EQUAL -1)
      message(FATAL_ERROR
        "zmk-oowolf-lamp: hook missing in ${f}. Run "
        "zmk-oowolf-lamp/scripts/oowolf_patch.py on this workspace before "
        "building (the module's build workflow does this).")
    endif()
  endforeach()

  target_include_directories(app PRIVATE lib src)
  target_sources(app PRIVATE lib/tl03.c lib/tl03_nrf52840.c src/lamp.c src/gesture.c)
  if(CONFIG_ZMK_OOWOLF_HINTS)
    target_sources(app PRIVATE src/hints.c src/hint_render.c src/font.c)
  endif()
endif()
