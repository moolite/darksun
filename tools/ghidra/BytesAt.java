import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;

public class BytesAt extends GhidraScript {
    @Override
    public void run() throws Exception {
        for (String spec : getScriptArgs()) {
            String base = spec;
            int count = 128;
            int plus = spec.indexOf('+');
            if (plus >= 0) {
                try { count = Integer.parseInt(spec.substring(plus + 1)); } catch (Exception e) {}
                base = spec.substring(0, plus);
            }
            Address addr = toAddr(base);
            byte[] b = new byte[count];
            currentProgram.getMemory().getBytes(addr, b);
            println("=== " + spec + " -> " + addr);
            for (int i = 0; i < count; i += 16) {
                StringBuilder hex = new StringBuilder();
                StringBuilder asc = new StringBuilder();
                for (int j = 0; j < 16 && i + j < count; j++) {
                    int v = b[i + j] & 0xff;
                    hex.append(String.format("%02x ", v));
                    asc.append(v >= 0x20 && v < 0x7f ? (char) v : '.');
                }
                println(String.format("+%03x  %-48s %s", i, hex, asc));
            }
        }
    }
}
