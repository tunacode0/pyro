module pyro_top_tb;

    logic        clk;
    logic        rst;
    logic [7:0]  current_pc;
    logic [15:0] current_instr;
    logic [15:0] alu_result;

    pyro_top uut (
        .clk(clk),
        .rst(rst),
        .current_pc(current_pc),
        .current_instr(current_instr),
        .alu_result(alu_result)
    );

    // 10ns periyotlu saat sinyali
    always #5 clk = ~clk;

    initial begin
        clk = 0;
        rst = 1;
        #12;
        rst = 0; // Reset'i kaldır ve işlemciyi serbest bırak

        $display("=== PYRO OTONOM ISLEMCI CALISMAYA BASLADI ===\n");

        // 6 saat darbesi boyunca işlemciyi izle
        repeat (6) begin
            @(posedge clk);
            #2; // Sinyallerin oturmasını bekle
            $display("PC: %d | Komut: %b | ALU Sonuc: %d", 
                     current_pc, current_instr, alu_result);
        end

        $finish;
    end

endmodule