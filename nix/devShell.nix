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
    python3

    sdl3
    sdl3.dev
    xvfb

    # reverse engineering of DSUN.EXE: ghidra-analyzeHeadless plus the
    # scripts in tools/ghidra/ (see tools/ghidra/README.md)
    ghidra

    # DOSBox-X (SDL2) built with the internal debugger + heavy debug.
    # Correct configure switch is --enable-debug[=heavy] (NOT --enable-debugger).
    # This also compiles the upstream debugger MCP control server
    # (src/debug/debug_mcp.cpp, mcp_server=<port> in [dosbox]); nixpkgs
    # already supplies SDL2_net, so no extra flags are needed.
    (dosbox-x.overrideAttrs (a: {
      configureFlags = (a.configureFlags or []) ++ [ "--enable-debug=heavy" ];
      buildInputs = (a.buildInputs or []) ++ [ ncurses ];
    }))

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
    export CMAKE_PREFIX_PATH="${pkgs.sdl3.dev}:${pkgs.sdl3}:$CMAKE_PREFIX_PATH"
    export PKG_CONFIG_PATH="${pkgs.sdl3.dev}/lib/pkgconfig:${pkgs.sdl3}/lib/pkgconfig:$PKG_CONFIG_PATH"
  '';
}
