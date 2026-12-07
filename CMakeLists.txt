cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# Build only the feeding assistant and its declared dependencies.
idf_build_set_property(MINIMAL_BUILD ON)

project(FoloToy-AI-Passport)
