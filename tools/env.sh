# source tools/env.sh  -- ESP-IDF 6.1 environment for building here (component manager off: all components vendored)
export IDF_PATH=${IDF_PATH:-/opt/esp/esp-idf} IDF_TOOLS_PATH=${IDF_TOOLS_PATH:-/opt/esp/tools} IDF_COMPONENT_MANAGER=0
. $IDF_PATH/export.sh > /dev/null
