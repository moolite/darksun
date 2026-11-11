{
  description = "DarkSun — reimplementation";

  inputs = {
    nixpkgs.url = "nixpkgs/nixos-26.05";
    flakelight.url = "github:nix-community/flakelight";
    flakelight.inputs.nixpkgs.follows = "nixpkgs";
  };

  outputs = { flakelight, ... }:
    flakelight ./. {
      nixDir = ./nix;
      systems = [ "x86_64-linux" "aarch64-linux" "i686-linux" "armv7l-linux" "x86_64-darwin" "aarch64-darwin" ];
      nixpkgs.config.allowUnfree = true;
    };
}
