module alu #(parameter integer WIDTH = 16) (
    input  logic [WIDTH-1:0] a,
    input  logic [WIDTH-1:0] b,
    input  logic [2:0]  alu_op,    
    
    output logic [WIDTH-1:0] result,
    output logic        zero_flag  
);

    always_comb begin
        case (alu_op)
            3'b000: result = b;          
            3'b001: result = a + b;      
            3'b010: result = a - b;      
            3'b011: result = a * b;      
            3'b100: result = a / b;      
            3'b101: result = a & b;      
            3'b110: result = a | b;     
            3'b111: result = a ^ b;      
            default: result = '0;
        endcase
    end

    assign zero_flag = (result == '0) ? 1'b1 : 1'b0;

endmodule
