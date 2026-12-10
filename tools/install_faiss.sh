#!/usr/bin/env bash
# Build and install the faiss C++ library (CPU only) into ~/.local.
# Homebrew's faiss formula fails on macOS 14: it builds Metal GPU shaders, which need full Xcode.
# Needs Homebrew's cmake, libomp, and openblas. Takes a few minutes.
set -euo pipefail
version="${1:-1.15.1}"   # the same version as the Python package in pyproject.toml
prefix="$HOME/.local"
omp="$(brew --prefix libomp)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

curl -sL "https://github.com/facebookresearch/faiss/archive/refs/tags/v$version.tar.gz" | tar xz -C "$work"
cd "$work/faiss-$version"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON -DBUILD_TESTING=OFF \
  -DFAISS_ENABLE_GPU=OFF -DFAISS_ENABLE_METAL=OFF -DFAISS_ENABLE_PYTHON=OFF -DFAISS_ENABLE_EXTRAS=OFF \
  -DFAISS_ENABLE_MKL=OFF -DFAISS_OPT_LEVEL=generic \
  -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_INSTALL_RPATH="$prefix/lib" \
  -DOpenMP_CXX_FLAGS="-Xclang -fopenmp -I$omp/include" -DOpenMP_CXX_LIB_NAMES=omp \
  -DOpenMP_omp_LIBRARY="$omp/lib/libomp.dylib" \
  -DBLA_VENDOR=OpenBLAS -DCMAKE_PREFIX_PATH="$(brew --prefix openblas)"
cmake --build build -j "$(sysctl -n hw.ncpu)"
cmake --install build
echo "faiss $version installed in $prefix"
