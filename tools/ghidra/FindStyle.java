// FindStyle.java — locate uses of the GPL print style operands (0x62, 0x73).
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;
import ghidra.program.model.scalar.Scalar;

public class FindStyle extends GhidraScript {
    @Override
    public void run() throws Exception {
        Listing listing = currentProgram.getListing();
        InstructionIterator it = listing.getInstructions(true);
        int hits = 0;
        while (it.hasNext() && !monitor.isCancelled()) {
            Instruction ins = it.next();
            for (int i = 0; i < ins.getNumOperands(); i++) {
                for (Object o : ins.getOpObjects(i)) {
                    if (!(o instanceof Scalar)) continue;
                    long v = ((Scalar) o).getUnsignedValue();
                    if (v == 0x62 || v == 0x73) {
                        Function f = getFunctionContaining(ins.getAddress());
                        println(String.format("%s  %s  in %s",
                                ins.getAddress(), ins,
                                f == null ? "<no function>" : f.getName()));
                        hits++;
                    }
                }
            }
        }
        println("hits=" + hits + " program=" + currentProgram.getName());
    }
}
