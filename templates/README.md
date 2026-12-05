# Compiled Language Templates

This directory contains starter projects (and libs) for the compiled languages we support via `script: wasm`.  Currently this list includes:

- Zig (low-level)
- D (low-level)
- Go (via TinyGo)
- C
- Rust
- Nim

We could easily support these as well, with contributor help:

- C++
- Nelua
- Odin
- Wat

What is needed?  Pull over the example build/template scripts from the [WASM-4](https://wasm4.org) project [templates](https://github.com/aduros/wasm4/tree/main/cli/assets/templates).  These are typically well done and well maintained so they are a great starting point.

- Remove `wasm4.h`.  
- Replace with `tic80.h`
- Implement the core API wrapper for your language
- Implement "nice to haves" to make the API easier to use in your language

If you're interested in helping start by posting on the overarching GitHub topic:

https://github.com/nesbox/TIC-80/issues/1784



## Running a wasm cart on the web: wasm3 or shared memory

On the web, a `script: wasm` cart can run in one of two web players, and **nothing in the cart or in
your language's build changes between them**: you write, build and import the cart exactly as described
in your template's README. Only the way you export the HTML game differs.

| web player | how | what it is |
|---|---|---|
| wasm3 (default) | `export html game.zip` | the cart is interpreted by wasm3, which is compiled into the player |
| shared memory | `export html game.zip wasmshared=1` | the cart is instantiated as a second, real WebAssembly module by the browser's own engine, over the player's linear memory |

From the command line:

```
tic80 --cli --fs . --cmd "load game.tic & export html game.zip wasmshared=1 & exit"
```

These are two separate builds of the web player (a player never carries both runtimes): `wasmshared=1`
makes the export pick the `-shared` one (`html-shared` instead of `html`). The page and the cart are the
same either way. The flag has no effect on native exports, nor on carts in other languages.

To build the shared-memory player yourself:

```
emcmake cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_WITH_WASM=ON -DBUILD_WASM_SHARED_MEMORY=ON ..
```

It is a good deal faster for compute-heavy carts (about 10x on a particle simulation that is all
arithmetic; carts that spend most of their frame inside the TIC-80 API gain less, since the API calls cost
the same in both). Things to know:

- **The cart has to stay inside 256 KiB of memory** (4 wasm pages, 96 KiB of which are TIC-80's RAM). The
  templates already do: they reserve the first 96 KiB and set `max_memory` to 4 pages. wasm3 enforces that
  limit; the shared player cannot, so a cart that reads or writes above 256 KiB, or calls `memory.grow`,
  corrupts the player instead of trapping.
- The cart's wasm is compiled asynchronously (browsers do not allow compiling a module of any size
  synchronously on the main thread), so it starts a few frames after the page loads.
