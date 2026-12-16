module register_file_tb;

    logic        clk;
    logic        rst;
    logic        reg_write;
    logic [2:0]  rsrc1_addr, rsrc2_addr, rdest_addr;
    logic [15:0] write_data;
    logic [15:0] rsrc1_data, rsrc2_data;

    // Unit Under Test (UUT)
    register_file uut (
        .clk(clk), .rst(rst), .reg_write(reg_write),
        .rsrc1_addr(rsrc1_addr), .rsrc2_addr(rsrc2_addr), .rdest_addr(rdest_addr),
        .write_data(write_data),
        .rsrc1_data(rsrc1_data), .rsrc2_data(rsrc2_data)
    );

    // Saat (Clock) Sinyali Üretici (Her 5ns'de bir durum değiştirir)
    always #5 clk = ~clk;

    initial begin
        clk = 0; rst = 1; reg_write = 0; #10;
        rst = 0; // Sıfırlamayı kaldır

        // TEST 1: R1'e 42 (0x002A) yazalım
        rdest_addr = 3'b001; write_data = 16'd42; reg_write = 1; #10;
        reg_write = 0;

        // TEST 2: R2'ye 100 yazalım
        rdest_addr = 3'b010; write_data = 16'd100; reg_write = 1; #10;
        reg_write = 0;

        // TEST 3: R1 ve R2'den aynı anda okuyalım
        rsrc1_addr = 3'b001; rsrc2_addr = 3'b010; #5;
        $display("[OKUMA] R1 = %d, R2 = %d", rsrc1_data, rsrc2_data);

        // TEST 4: R0'a yazmayı dene (Sıfır kalmalı!)
        rdest_addr = 3'b000; write_data = 16'd999; reg_write = 1; #10;
        reg_write = 0;
        
        rsrc1_addr = 3'b000; #5;
        $display("[R0 KONTROL] R0 = %d (0 Olmalı!)", rsrc1_data);

        $finish;
    end

endmodule