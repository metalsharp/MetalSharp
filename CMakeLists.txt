cmake_minimum_required(VERSION 3.24)
# The app version lives here: app-gpui/package-app.sh and tag-release.yml read it, and
# tools/release/set-version.sh rewrites it. Nothing is built with CMake.
project(metalsharp VERSION 1.11.0 LANGUAGES NONE)
