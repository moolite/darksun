// Xrefs.java — print every call site of a function with its neighbourhood.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;

public class Xrefs extends GhidraScript {
    @Override
    public void run() throws Exception {
        Address target = toAddr(getScriptArgs()[0]);
        Function f = getFunctionAt(target);
        println("target " + target + " = " + (f == null ? "<none>" : f.getName()));
        ReferenceIterator it = currentProgram.getReferenceManager().getReferencesTo(target);
        int n = 0;
        while (it.hasNext() && n < 40) {
            Reference r = it.next();
            Address from = r.getFromAddress();
            Instruction ins = getInstructionAt(from);
            Function caller = getFunctionContaining(from);
            println("--- " + from + " in " + (caller == null ? "<none>" : caller.getName()));
            // a few instructions of context before the call
            Instruction p = ins == null ? null : ins.getPrevious();
            for (int i = 0; i < 6 && p != null; i++) { println("    " + p.getAddress() + "  " + p); p = p.getPrevious(); }
            if (ins != null) println("  > " + ins.getAddress() + "  " + ins);
            n++;
        }
        println("refs=" + n);
    }
}
