pkgs: pkgs.stdenv.mkDerivation {
  pname = "slop";
  version = "0.1.0";
  src = ./../..;

  nativeBuildInputs = with pkgs; [ gnumake gcc pkg-config curlMinimal ];
  buildInputs = with pkgs; [ openssl curlMinimal ];

  installPhase = ''
    mkdir -p $out/bin
    cp slop $out/bin/
  '';

  meta = {
    description = "a minimalistic sloppy multiplatform cli coding agent";
    mainProgram = "slop";
    license = pkgs.lib.licenses.agpl3Plus;
  };
}
