{ lib, python3Packages, fetchurl }:

python3Packages.buildPythonPackage rec {
  pname = "mcp";
  version = "1.29.1";
  format = "wheel";

  src = fetchurl {
    url = "https://files.pythonhosted.org/packages/0b/04/d6b4fb82eefe9e81807aabca1ac98f460ae0883974b83a997aaa20c52545/mcp-1.29.1-py3-none-any.whl";
    hash = "sha256-tjEO61kVMwDEq4ua7ExS9IGaLWqOQp60PZCL7Xx4Nkg=";
  };

  # mcp-x-mcp pins mcp < 2.0 because 2.0 removed mcp.server.fastmcp.
  propagatedBuildInputs = with python3Packages; [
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
  ];

  doCheck = false;

  meta = {
    description = "Model Context Protocol Python SDK (1.x line)";
    homepage = "https://modelcontextprotocol.io";
    license = lib.licenses.mit;
  };
}
