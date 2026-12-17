module instruction_decoder_tb;

    logic [15:0] instruction;
    logic [3:0]  opcode;
    logic [2:0]  rdest_addr, rsrc1_addr, rsrc2_addr;
    logic [5:0]  imm_val;
    logic        reg_write, alu_src;

    instruction_decoder uut (
        .instruction(instruction),
        .opcode(opcode),
        .rdest_addr(rdest_addr),
        .rsrc1_addr(rsrc1_addr),
        .rsrc2_addr(rsrc2_addr),
        .imm_val(imm_val),
        .reg_write(reg_write),
        .alu_src(alu_src)
    );

    initial begin
        // TEST 1: LI R1, 42  -> 0000_001_000_001010
        instruction = 16'b0000_001_000_001010; #5;
        $display("[DECODE TEST 1 - LI]");
        $display("Opcode: %b, Rdest: R%d, Imm: %d, RegWrite: %b, AluSrc: %b", 
                 opcode, rdest_addr, imm_val, reg_write, alu_src);

        // TEST 2: SUB R4, R2, R1 -> 0010_100_010_001000
        instruction = 16'b0010_100_010_001000; #5;
        $display("\n[DECODE TEST 2 - SUB]");
        $display("Opcode: %b, Rdest: R%d, Rsrc1: R%d, Rsrc2: R%d, RegWrite: %b, AluSrc: %b", 
                 opcode, rdest_addr, rsrc1_addr, rsrc2_addr, reg_write, alu_src);

        $finish;
    end

endmodule