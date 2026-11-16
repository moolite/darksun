// FindBytes.java — scan initialized memory for a byte pattern, report function.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.mem.*;

public class FindBytes extends GhidraScript {
    @Override
    public void run() throws Exception {
        byte[] pat = new byte[getScriptArgs()[0].length() / 2];
        for (int i = 0; i < pat.length; i++)
            pat[i] = (byte) Integer.parseInt(getScriptArgs()[0].substring(i * 2, i * 2 + 2), 16);
        Memory mem = currentProgram.getMemory();
        Address a = mem.getMinAddress();
        int hits = 0;
        while (a != null && !monitor.isCancelled()) {
            Address found = mem.findBytes(a, pat, null, true, monitor);
            if (found == null) break;
            Function f = getFunctionContaining(found);
            println(String.format("%s  in %s", found, f == null ? "<none>" : f.getName()));
            hits++;
            a = found.add(1);
            if (hits > 40) break;
        }
        println("hits=" + hits);
    }
}
