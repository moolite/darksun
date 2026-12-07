# Autoloaded as `devShell`.
pkgs: {
  packages = with pkgs; [
    bmake
    gcc
    gdb
    file
    ccls
    clang-tools
    nixd
    nixpkgs-fmt
    cmake
    ninja
    pkg-config
    (python3.withPackages (ps: [ ps.pillow ]))

    sdl3
    sdl3.dev
    sdl3-ttf
    xvfb

    # Offline HLSL -> SPIR-V/DXIL/MSL for the SDL_GPU backend. Optional at
    # build time: the committed blobs under platform/sdl3/shaders/prebuilt
    # are the fallback (see tools/build_shaders.py).
    sdl3-shadercross

    # reverse engineering of DSUN.EXE: ghidra-analyzeHeadless plus the
    # scripts in tools/ghidra/ (see tools/ghidra/README.md)
    ghidra

    # DOSBox-X (SDL2) with the internal debugger + heavy debug and the
    # debugger MCP control server; local patches are applied from
    # tools/debug/dosbox-patches/ (see nix/packages/dosbox-x-debug.nix).
    (import ./packages/dosbox-x-debug.nix { inherit pkgs; })

    # runtime
    libGL
    libglvnd
    wayland
    libxkbcommon
  ];
  shellHook = ''
    # runtime
    # NOTE: use the SYSTEM GL stack (one mesa/wayland closure from
    # /run/opengl-driver + current-system). Mixing nixpkgs-pinned
    # libwayland (1.25) with /run/opengl-driver mesa (linked 1.26) puts
    # two libwayland versions in one process and mesa's EGL Wayland
    # platform then fails (0x300c), killing every GL renderer.
    export LD_LIBRARY_PATH=/run/opengl-driver/lib:/run/current-system/sw/lib''${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}

    # build
    export CMAKE_PREFIX_PATH="${pkgs.sdl3.dev}:${pkgs.sdl3}:${pkgs.sdl3-ttf}:$CMAKE_PREFIX_PATH"
    export PKG_CONFIG_PATH="${pkgs.sdl3.dev}/lib/pkgconfig:${pkgs.sdl3}/lib/pkgconfig:$PKG_CONFIG_PATH"
  '';
}
