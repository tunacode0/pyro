// Archival addition (2026-12-17), not part of the original Pyro-16 sources.
// Full-system bench based on the template in docs/TESTING.md section 3: it
// traces 30 cycles of pyro_top running ./program.hex, then prints the final
// state of every register and data-memory word 10.
`timescale 1ns/1ps
module trace_tb;
    logic clk = 0;
    logic rst;
    logic [7:0]  pc;
    logic [15:0] instr;
    logic [15:0] alu_res;

    pyro_top dut (
        .clk(clk), .rst(rst),
        .current_pc(pc), .current_instr(instr), .alu_result(alu_res)
    );

    always #5 clk = ~clk;

    initial begin
        rst = 1;
        #12 rst = 0;
        repeat (30) begin
            @(posedge clk);
            #1;
            $display("t=%0t PC=%0d instr=%b R1=%0d R2=%0d R3=%0d R4=%0d MEM[10]=%0d",
                $time, pc, instr,
                dut.datapath.regfile.registers[1],
                dut.datapath.regfile.registers[2],
                dut.datapath.regfile.registers[3],
                dut.datapath.regfile.registers[4],
                dut.datapath.dmem.mem[10]);
        end
        $display("FINAL R1=%0d R2=%0d R3=%0d R4=%0d R5=%0d R6=%0d R7=%0d MEM[10]=%0d",
            dut.datapath.regfile.registers[1], dut.datapath.regfile.registers[2],
            dut.datapath.regfile.registers[3], dut.datapath.regfile.registers[4],
            dut.datapath.regfile.registers[5], dut.datapath.regfile.registers[6],
            dut.datapath.regfile.registers[7], dut.datapath.dmem.mem[10]);
        $finish;
    end
endmodule
