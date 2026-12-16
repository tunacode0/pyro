module program_counter (
    input  logic       clk,
    input  logic       rst,
    input  logic       pc_src_sel,   // 1 = branch/jump hedefine atla, 0 = pc+1 devam et
    input  logic [7:0] pc_target,    // Atlanacak hedef adres
    output logic [7:0] pc 
);

    always_ff @(posedge clk or posedge rst) begin
        if (rst) begin
            pc <= 8'h00; 
        end else if (pc_src_sel) begin
            pc <= pc_target;      // Branch alındı veya JMP -> hedefe atla
        end else begin
            pc <= pc + 1'b1;      // Normal akış: bir sonraki komut
        end
    end 

endmodule