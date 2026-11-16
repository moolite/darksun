// FindDispatch.java — functions holding many small immediate compares: the
// GPL interpreter's opcode dispatch shows up as such a chain.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;
import ghidra.program.model.scalar.Scalar;
import java.util.*;

public class FindDispatch extends GhidraScript {
    @Override
    public void run() throws Exception {
        Map<Function, Integer> counts = new HashMap<>();
        InstructionIterator it = currentProgram.getListing().getInstructions(true);
        while (it.hasNext() && !monitor.isCancelled()) {
            Instruction ins = it.next();
            String m = ins.getMnemonicString().toUpperCase();
            if (!m.equals("CMP")) continue;
            for (int i = 0; i < ins.getNumOperands(); i++)
                for (Object o : ins.getOpObjects(i))
                    if (o instanceof Scalar) {
                        long v = ((Scalar) o).getUnsignedValue();
                        if (v <= 0x80) {
                            Function f = getFunctionContaining(ins.getAddress());
                            if (f != null)
                                counts.merge(f, 1, Integer::sum);
                        }
                    }
        }
        List<Map.Entry<Function, Integer>> list = new ArrayList<>(counts.entrySet());
        list.sort((a, b) -> b.getValue() - a.getValue());
        for (int i = 0; i < list.size() && i < 12; i++)
            println(String.format("%5d compares  %s  @ %s", list.get(i).getValue(),
                    list.get(i).getKey().getName(),
                    list.get(i).getKey().getEntryPoint()));
        println("functions scanned: " + list.size());
    }
}
