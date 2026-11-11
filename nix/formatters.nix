# Autoloaded as `formatters`. Scoped to nix files only: flakelight's
# builtin formatters run prettier over markdown, which fights
# hand-written prose (SPEC.md, docs/*.md).
pkgs: {
  "*.c" = "${pkgs.clang-tools}/bin/clang-format";
  "*.h" = "${pkgs.clang-tools}/bin/clang-format";
  "*.nix" = "${pkgs.nixpkgs-fmt}/bin/nixpkgs-fmt";
}
