import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;

public class DumpAt extends GhidraScript {
    @Override
    public void run() throws Exception {
        DecompInterface decomp = new DecompInterface();
        decomp.openProgram(currentProgram);
        for (String spec : getScriptArgs()) {
            Address addr = toAddr(spec);
            Function func = getFunctionAt(addr);
            if (func == null) { try { func = createFunction(addr, null); } catch (Exception e) { println("createFunction: " + e); } }
            println("=== " + spec + " -> " + addr + " function=" + (func == null ? "none" : func.getName()));
            if (func == null) {
                println("instruction: " + getInstructionAt(addr));
                continue;
            }
            DecompileResults result = decomp.decompileFunction(func, 60, monitor);
            if (result != null && result.decompileCompleted()) {
                println(result.getDecompiledFunction().getC());
            } else {
                println("decompile failed: " + (result == null ? "null" : result.getErrorMessage()));
            }
        }
    }
}
