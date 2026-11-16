import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.listing.InstructionIterator;

public class DisasmAt extends GhidraScript {
    @Override
    public void run() throws Exception {
        for (String spec : getScriptArgs()) {
            String base = spec;
            int count = 80;
            int plus = spec.indexOf('+');
            if (plus >= 0) {
                try { count = Integer.parseInt(spec.substring(plus + 1)); } catch (Exception e) {}
                base = spec.substring(0, plus);
            }
            Address addr = toAddr(base);
            println("=== " + spec + " -> " + addr);
            InstructionIterator it = currentProgram.getListing().getInstructions(addr, true);
            for (int i = 0; i < count && it.hasNext(); i++) {
                Instruction ins = it.next();
                println(ins.getAddress() + "  " + ins);
            }
        }
    }
}
