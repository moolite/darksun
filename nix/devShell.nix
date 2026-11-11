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

    # DOSBox with the classic built-in debugger (--enable-debug);
    # upstream fails against modern ncurses without NCURSES_INTERNALS.
    (dosbox.overrideAttrs (a: {
      configureFlags = (a.configureFlags or []) ++ [ "--enable-debug" ];
      env.NIX_CFLAGS_COMPILE = (a.NIX_CFLAGS_COMPILE or "") + " -DNCURSES_INTERNALS";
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
    export LD_LIBRARY_PATH=${pkgs.lib.makeLibraryPath [ pkgs.sdl3 pkgs.libGL pkgs.libglvnd pkgs.vulkan-loader pkgs.mesa ]}:/run/opengl-driver/lib''${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}

    # build
    export CMAKE_PREFIX_PATH="${pkgs.sdl3.dev}:${pkgs.sdl3}:$CMAKE_PREFIX_PATH"
    export PKG_CONFIG_PATH="${pkgs.sdl3.dev}/lib/pkgconfig:${pkgs.sdl3}/lib/pkgconfig:$PKG_CONFIG_PATH"
  '';
}
