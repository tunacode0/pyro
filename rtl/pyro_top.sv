module pyro_top (
    input  logic        clk,
    input  logic        rst,
    
    output logic [7:0]  current_pc,   
    output logic [15:0] current_instr,
    output logic [15:0] alu_result    
);

    logic [7:0]  pc;
    logic [15:0] instruction;
    logic        pc_src_sel;
    logic [7:0]  pc_target;

    assign current_pc    = pc;
    assign current_instr = instruction;

    program_counter pc_unit (
        .clk(clk),
        .rst(rst),
        .pc_src_sel(pc_src_sel),
        .pc_target(pc_target),
        .pc(pc)
    );

    instruction_memory imem (
        .addr(pc),
        .instruction(instruction)
    );

    pyro_datapath datapath (
        .clk(clk),
        .rst(rst),
        .instruction(instruction),
        .pc(pc),
        .alu_result(alu_result),
        .rsrc1_data(),
        .rsrc2_data(),
        .pc_src_sel(pc_src_sel),
        .pc_target(pc_target)
    );

endmodule
