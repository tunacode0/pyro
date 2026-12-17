module pyro_datapath_tb;

    logic        clk;
    logic        rst;
    logic [15:0] instruction;
    logic [15:0] alu_result;
    logic [15:0] rsrc1_data, rsrc2_data;

    // Datapath Bağlantısı
    pyro_datapath uut (
        .clk(clk),
        .rst(rst),
        .instruction(instruction),
        .alu_result(alu_result),
        .rsrc1_data(rsrc1_data),
        .rsrc2_data(rsrc2_data)
    );

    // Saat Sinyali
    always #5 clk = ~clk;

    initial begin
        clk = 0; rst = 1; instruction = 0; #10;
        rst = 0; // Sıfırlamayı kaldır

        $display("=== PYRO ISLEMCI PROGRAM SIMULASYONU BASLIYOR ===\n");

        // 1. KOMUT: LI R1, 15 (Opcode: 0000, Rdest: 001, Imm: 001111)
        instruction = 16'b0000_001_000_001111; #10;
        $display("[KOMUT 1] LI R1, 15 -> R1 yuklendi.");

        // 2. KOMUT: LI R2, 25 (Opcode: 0000, Rdest: 010, Imm: 011001)
        instruction = 16'b0000_010_000_011001; #10;
        $display("[KOMUT 2] LI R2, 25 -> R2 yuklendi.");

        // 3. KOMUT: ADD R3, R1, R2 (Opcode: 0001, Rdest: 011, Rsrc1: 001, Rsrc2: 010)
        instruction = 16'b0001_011_001_010_000; #10;
        $display("[KOMUT 3] ADD R3, R1, R2 -> Sonuc (R3): %d (Beklenen: 40)", alu_result);

        // 4. KOMUT: SUB R4, R3, R1 (Opcode: 0010, Rdest: 100, Rsrc1: 011, Rsrc2: 001)
        instruction = 16'b0010_100_011_001_000; #10;
        $display("[KOMUT 4] SUB R4, R3, R1 -> Sonuc (R4): %d (Beklenen: 25)", alu_result);

        $finish;
    end

endmodule