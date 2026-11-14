{ lib
, pkgs
, stdenv
, python3
, python3Packages
, fetchFromGitHub
, makeWrapper
, dosbox-x
, xvfb
}:

let
  mcp = pkgs.callPackage ./mcp-1.nix { };
  python = python3.withPackages (ps: with ps; [
    anyio
    httpx
    httpx-sse
    jsonschema
    pydantic
    pydantic-settings
    pyjwt
    cryptography
    python-multipart
    sse-starlette
    starlette
    typing-extensions
    typing-inspection
    uvicorn
    numpy
    pillow
    python-xlib
  ]);
in
stdenv.mkDerivation rec {
  pname = "dosbox-x-mcp";
  version = "0.2.0";

  src = fetchFromGitHub {
    owner = "md0-code";
    repo = "dosbox-x-mcp";
    rev = "34c106c1292f99a3f1aebd767147c5bdac7a14de";
    hash = "sha256-vvZoW9XTRu6d+387XkVWzwPtyxvhW1nLuAMp++wko74=";
  };

  nativeBuildInputs = [ makeWrapper ];

  installPhase = ''
    mkdir -p $out/lib/dosbox-x-mcp $out/libexec $out/bin
    cp -r src $out/lib/dosbox-x-mcp/src

    cat > $out/libexec/dosbox-x-mcp <<EOF
    #!${python}/bin/python
    import sys
    sys.path.insert(0, "$out/lib/dosbox-x-mcp/src")
    from dosbox_mcp.server import main
    main()
    EOF
    chmod +x $out/libexec/dosbox-x-mcp

    makeWrapper $out/libexec/dosbox-x-mcp $out/bin/dosbox-x-mcp \
      --set-default DOSBOX_MCP_EXECUTABLE ${dosbox-x}/bin/dosbox-x \
      --set PYTHONPATH "$out/lib/dosbox-x-mcp/src:${mcp}/${python3.sitePackages}:${python}/${python3.sitePackages}" \
      --prefix PATH : ${lib.makeBinPath [ xvfb ]}
  '';

  meta = {
    description = "MCP server for driving a DOSBox-X guest headlessly";
    homepage = "https://github.com/md0-code/dosbox-x-mcp";
    license = lib.licenses.mit;
    mainProgram = "dosbox-x-mcp";
  };
}
