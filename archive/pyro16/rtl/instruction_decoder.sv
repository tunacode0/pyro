module instruction_decoder (
    input  logic [15:0] instruction, 
    
    output logic [3:0]  opcode,      
    output logic [2:0]  rdest_addr,  
    output logic [2:0]  rsrc1_addr, 
    output logic [2:0]  rsrc2_addr, 
    output logic [5:0]  imm_val,     
    output logic [7:0]  jump_addr,   

    // Kontrol Sinyalleri
    output logic        reg_write,   
    output logic        alu_src,     
    output logic        is_jump,     
    output logic        is_beq,     
    output logic        is_bne,     
    output logic        is_load,   
    output logic        is_store    
);

    // 16-Bitlik Komut Kablosunu Parçalara Ayırma 
    assign opcode     = instruction[15:12];
    assign rdest_addr = instruction[11:9];
    assign rsrc1_addr = instruction[8:6];
    assign rsrc2_addr = instruction[5:3];
    assign imm_val    = instruction[5:0];
    assign jump_addr  = instruction[7:0];

    // Opcode'a göre Kontrol Sinyallerini Üretme
    always_comb begin
        reg_write = 1'b0;
        alu_src   = 1'b0;
        is_jump   = 1'b0;
        is_beq    = 1'b0;
        is_bne    = 1'b0;
        is_load   = 1'b0;
        is_store  = 1'b0;

        case (opcode)
            4'b0000: begin 
                reg_write = 1'b1; 
                alu_src   = 1'b1; 
            end
            
            4'b0001, 4'b0010, 4'b0011, 4'b0100, 4'b0101, 4'b0110, 4'b0111: begin 
                // ADD, SUB, MUL, DIV, AND, OR, XOR 
                reg_write = 1'b1; 
                alu_src   = 1'b0; 
            end

            4'b1000: begin // JMP addr8 (Koşulsuz dallanma)
                is_jump = 1'b1;
            end

            4'b1001: begin // BEQ rdest_addr(rs1), rsrc1_addr(rs2), imm_val(offset)
                is_beq = 1'b1;
            end

            4'b1010: begin // BNE rdest_addr(rs1), rsrc1_addr(rs2), imm_val(offset)
                is_bne = 1'b1;
            end

            4'b1011: begin // LOAD rdest_addr(Rdest), rsrc1_addr(Rbase) -> Rdest = MEM[Rbase]
                reg_write = 1'b1;
                is_load   = 1'b1;
            end

            4'b1100: begin // STORE rdest_addr(Rdata), rsrc1_addr(Rbase) -> MEM[Rbase] = Rdata
                is_store = 1'b1;
            end
            
            default: begin
                reg_write = 1'b0;
                alu_src   = 1'b0;
            end
        endcase
    end

endmodule