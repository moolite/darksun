// FindScalar.java — find code instructions using the given immediate scalars.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;
import ghidra.program.model.scalar.Scalar;

public class FindScalar extends GhidraScript {
    @Override
    public void run() throws Exception {
        InstructionIterator it = currentProgram.getListing().getInstructions(true);
        int hits = 0;
        while (it.hasNext() && !monitor.isCancelled()) {
            Instruction ins = it.next();
            for (int i = 0; i < ins.getNumOperands(); i++) {
                for (Object o : ins.getOpObjects(i)) {
                    if (!(o instanceof Scalar)) continue;
                    long v = ((Scalar) o).getUnsignedValue();
                    for (String spec : getScriptArgs()) {
                        long want = Long.parseLong(spec.replace("0x", ""), 16);
                        if (v != want) continue;
                        Function f = getFunctionContaining(ins.getAddress());
                        println(String.format("%s %s  %s  in %s",
                                spec, ins.getAddress(), ins,
                                f == null ? "<none>" : f.getName()));
                        hits++;
                    }
                }
            }
        }
        println("hits=" + hits);
    }
}
