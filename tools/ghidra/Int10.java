// Int10.java — find INT 10h calls with AH=0x10 (set individual DAC registers).
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;
import ghidra.program.model.scalar.Scalar;

public class Int10 extends GhidraScript {
    @Override
    public void run() throws Exception {
        InstructionIterator it = currentProgram.getListing().getInstructions(true);
        int hits = 0;
        while (it.hasNext() && !monitor.isCancelled()) {
            Instruction ins = it.next();
            String m = ins.getMnemonicString().toUpperCase();
            if (!m.startsWith("INT")) continue;
            String ops = ins.toString().toUpperCase();
            if (!ops.contains("10H")) continue;
            // walk back for the AH/AL setup
            Instruction p = ins.getPrevious();
            StringBuilder ctx = new StringBuilder();
            boolean dac = false;
            for (int i = 0; i < 8 && p != null; i++) {
                String s = p.toString().toUpperCase();
                ctx.insert(0, p.getAddress() + " " + s + " | ");
                if (s.contains("AH,0X10")) dac = true;
                p = p.getPrevious();
            }
            Function f = getFunctionContaining(ins.getAddress());
            if (dac) {
                println("DAC " + ins.getAddress() + " in " + (f == null ? "<none>" : f.getName()) + " :: " + ctx);
                hits++;
            }
        }
        println("dac_hits=" + hits);
    }
}
