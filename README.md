<div align="center">

# Systems Notebook

**Databases, parallel algorithms, operating systems, and vector search in C++ and Python, to implement and play&nbsp;with**

[![C++](https://img.shields.io/badge/C%2B%2B-20-3b82f6)](notebook/)
[![Python](https://img.shields.io/badge/python-3.12-3b82f6)](python/)
[![faiss](https://img.shields.io/badge/faiss-1.15-8b5cf6)](https://github.com/facebookresearch/faiss)

</div>

<p align="center"><b>Lam Nguyen</b></p>

Algorithms and data structures for contests live in the [competitive programming notebook](https://github.com/lamng3/competitive-programming-notebook). This notebook is for systems topics, where the point is to build a thing and measure&nbsp;it.

## 📦 What's inside

| Area | Contents |
|:--|:--|
| Databases | Bloom and cuckoo filters, a count-min sketch, a skip list, a quadtree, adaptive radix trees, and cache eviction (FIFO, LRU, LFU, 2Q), in [`notebook/databases/`](notebook/databases) and [`python/databases/`](python/databases) |
| Parallel algorithms | [ParlayLib](https://github.com/cmuparlay/parlaylib) programs following CMSC 858N, timed against sequential versions, in [`notebook/parallel/`](notebook/parallel/README.md) |
| Vector search | [faiss](https://github.com/facebookresearch/faiss) installed for C++ and Python, to build indexes like HNSW&nbsp;with |

```text
notebook/     C++: databases/, parallel/
python/       Python: databases/
templates/    parlay.cpp, a blank file with ParlayLib
tools/        cppar (check and time parallel code), sysunit (run a unit test), install_faiss.sh
```

## ⚙ Setup

Clone the repository, add this block to `~/.zshrc` with `SYS_ROOT` set to where you cloned it, then&nbsp;run `source ~/.zshrc`.

```zsh
export SYS_ROOT="$HOME/path/to/systems-notebook"
cppar() { python3 "$SYS_ROOT/tools/cppar.py" "$@"; }
sysunit() { python3 "$SYS_ROOT/tools/sysunit.py" "$@"; }
faissbuild() {  # faissbuild x.cpp -> ./x, linked against faiss in ~/.local
    g++ -std=c++20 -O2 "$1" -I"$HOME/.local/include" -I"$(brew --prefix libomp)/include" \
        -L"$HOME/.local/lib" -lfaiss -Wl,-rpath,"$HOME/.local/lib" -o "${1%.cpp}"
}
```

## 🛠 Tools

```sh
sysunit --list               # every unit test
sysunit bloomfilter          # the C++ and Python tests for the Bloom filter
cppar hillis_steele_scan     # time a parallel algorithm on 1, 2, 4, ... threads
cppar map --check            # check it against the sequential version, with sanitizers
```

`cppar` fetches ParlayLib into `third_party/parlaylib` the first time. See [`notebook/parallel/`](notebook/parallel/README.md) for writing a new parallel&nbsp;program.

## 🔎 Vector search with faiss

Python uses [uv](https://docs.astral.sh/uv/), which installs faiss and NumPy into `.venv` on the first&nbsp;run:

```sh
uv run python -c "import faiss; print(faiss.__version__)"
uv run python my_index.py
```

C++ uses the faiss library in `~/.local`, built by [`tools/install_faiss.sh`](tools/install_faiss.sh) (Homebrew's formula fails on macOS 14, because it builds Metal shaders that need full Xcode). Build a file with `faissbuild` from the setup&nbsp;block:

```sh
faissbuild my_index.cpp && ./my_index
```

Both sides use faiss 1.15.1, the newest release with Python wheels for macOS 14. `faiss::IndexHNSWFlat` (C++) and `faiss.IndexHNSWFlat` (Python) build an HNSW&nbsp;graph.
