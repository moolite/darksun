# DOSBox-X with the internal debugger, heavy debug and the upstream debugger
# MCP control server (src/debug/debug_mcp.cpp, `mcp_server=<port>`).
#
# Local patches live in tools/debug/dosbox-patches/ and are listed in
# `localPatches` below; keep them as unified diffs against the nixpkgs
# dosbox-x source so a nixpkgs bump fails loudly instead of silently
# dropping the feature.
{ pkgs ? import <nixpkgs> { } }:
let
  patchDir = ../../tools/debug/dosbox-patches;
  localPatches = [
    "${patchDir}/0001-key-chords.patch"
    "${patchDir}/0002-mcp-verbs.patch"
    "${patchDir}/0003-read-watch.patch"
    "${patchDir}/0004-mcp-main-loop.patch"
    "${patchDir}/0005-mcp-mouse.patch"
    "${patchDir}/0006-mcp-screenshot.patch"
    "${patchDir}/0007-mcp-server.patch"
  ];
in
pkgs.dosbox-x.overrideAttrs (a: {
  configureFlags = (a.configureFlags or [ ]) ++ [ "--enable-debug=heavy" ];
  # SDL2_net is not optional: configure only defines C_SDL2_NET when the
  # library is found, and src/debug/debug_mcp.cpp (plus the MCP verbs in
  # tools/debug/dosbox-patches/) are compiled only under that guard. Without
  # it the binary has no `mcp_server` option at all and tools/debug/mcpc.py
  # times out waiting for a connection.
  buildInputs = (a.buildInputs or [ ]) ++ [ pkgs.ncurses pkgs.SDL2_net ];
  patches = (a.patches or [ ]) ++ localPatches;
})
