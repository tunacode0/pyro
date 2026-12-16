module pyro_datapath (
    input  logic        clk,
    input  logic        rst,
    input  logic [15:0] instruction,
    input  logic [7:0]  pc,            // Branch hedefini hesaplamak için mevcut PC lazım

    output logic [15:0] alu_result,
    output logic [15:0] rsrc1_data,
    output logic [15:0] rsrc2_data,

    output logic         pc_src_sel,   // program_counter'a: 1 = dallan, 0 = pc+1
    output logic [7:0]   pc_target     // program_counter'a: dallanılacak adres
);

    logic [3:0]  opcode;
    logic [2:0]  rdest_addr, rsrc1_addr, rsrc2_addr;
    logic [5:0]  imm_val;
    logic [7:0]  jump_addr;
    logic        reg_write, alu_src, is_jump, is_beq, is_bne, is_load, is_store;

    logic [15:0] alu_b_input;
    logic [15:0] write_data_mux;
    logic [15:0] rbranch_data;

    instruction_decoder decoder (
        .instruction(instruction),
        .opcode(opcode),
        .rdest_addr(rdest_addr),
        .rsrc1_addr(rsrc1_addr),
        .rsrc2_addr(rsrc2_addr),
        .imm_val(imm_val),
        .jump_addr(jump_addr),
        .reg_write(reg_write),
        .alu_src(alu_src),
        .is_jump(is_jump),
        .is_beq(is_beq),
        .is_bne(is_bne),
        .is_load(is_load),
        .is_store(is_store)
    );

    register_file regfile (
        .clk(clk),
        .rst(rst),
        .reg_write(reg_write),
        .rsrc1_addr(rsrc1_addr),
        .rsrc2_addr(rsrc2_addr),
        .rdest_addr(rdest_addr),
        .rbranch_addr(rdest_addr),   // Branch komutlarında bu alan "rdest" değil "rs1" olarak kullanılıyor
        .write_data(write_data_mux),
        .rsrc1_data(rsrc1_data),
        .rsrc2_data(rsrc2_data),
        .rbranch_data(rbranch_data)
    );

    // imm_val 6-bit işaretli (signed) kabul ediliyor -> 16 bite sign-extend.
    // Böylece "LI R1, -5" gibi negatif immediate'ler de doğru çalışır.
    // BEQ/BNE'de aynı alan branch offset'i olarak kullanılıyor.
    logic [15:0] imm_sext;
    assign imm_sext = {{10{imm_val[5]}}, imm_val};

    assign alu_b_input = (alu_src) ? imm_sext : rsrc2_data;

    // 3. ALU
    alu alu_unit (
        .a(rsrc1_data),
        .b(alu_b_input),
        .alu_op(opcode[2:0]),
        .result(alu_result),
        .zero_flag()
    );

    // --- BELLEK ERİŞİMİ (LOAD / STORE) ---
    // LOAD  Rdest, [Rbase]  -> rdest_addr  = Rdest (yazma hedefi, normal reg_write yolu)
    //                          rsrc1_addr  = Rbase (adres, zaten var olan rsrc1 okuma portundan gelir)
    // STORE Rdata, [Rbase]  -> rdest_addr  = Rdata (bu alan "hedef" değil "okunacak veri kaynağı",
    //                                                branch'te olduğu gibi rbranch portundan okunur)
    //                          rsrc1_addr  = Rbase (adres)
    logic [7:0]  mem_addr;
    logic [15:0] mem_read_data;

    assign mem_addr = rsrc1_data[7:0];   // Bellek 256 kelime, adresin alt 8 biti yeterli

    data_memory dmem (
        .clk(clk),
        .mem_write(is_store),
        .addr(mem_addr),
        .write_data(rbranch_data),       // STORE'da yazılacak veri (Rdata)
        .read_data(mem_read_data)
    );

    assign write_data_mux = (opcode == 4'b0000) ? imm_sext :
                             is_load             ? mem_read_data :
                                                    alu_result;

    // --- BRANCH / JUMP MANTIĞI ---
    // BEQ/BNE için karşılaştırma: rbranch_data (rs1) ile rsrc1_data (rs2).
    // (Decoder'da BEQ/BNE formatında rsrc1_addr alanı "rs2" görevi görüyor.)
    logic branch_equal;
    assign branch_equal = (rbranch_data == rsrc1_data);

    logic branch_taken;
    assign branch_taken = (is_beq && branch_equal) || (is_bne && !branch_equal);

    // Branch hedefi PC-relative: PC + 1 (bir sonraki komut) + signed offset
    logic [7:0] branch_target;
    assign branch_target = pc + 8'd1 + imm_sext[7:0];

    // JMP mutlak adresli: hedef doğrudan instruction[7:0]
    assign pc_src_sel = is_jump || branch_taken;
    assign pc_target  = is_jump ? jump_addr : branch_target;

endmodule
