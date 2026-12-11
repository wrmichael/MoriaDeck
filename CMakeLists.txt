cmake_minimum_required(VERSION 3.16)
# MoriaDeck: a Moria-style 3D dungeon crawler for the Waveshare ESP32-P4-WIFI6-Touch-LCD-7B (the RigDeck board),
# started from MultiDeck. The version comes from version.txt.
# All components are in components/ (no component manager needed).
set(EXTRA_COMPONENT_DIRS components)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(moriadeck)
