// Single-cycle Pyro. Both ports use byte addresses and combinational reads.
// Data reads return the containing little-endian word. Stores commit on posedge.
module pyro32(
    input logic clk, rst,
    output logic [31:0] pc,
    input logic [31:0] instr, rdata,
    output logic [31:0] addr, wdata,
    output logic [3:0] wstrb,
    output logic reading, halted, fault,
    output logic [31:0] result
);
    localparam LI=0, ADD=1, SUB=2, MUL=3, DIV=4, AND_=5, OR_=6, XOR_=7,
        JMP=8, BEQ=9, BNE=10, LOAD=11, STORE=12, ADDI=13, LUI=14,
        SHL=15, SHR=16, SAR=17, SLT=18, SLTU=19, SDIV=20, REM=21,
        SREM=22, LB=23, LBU=24, LH=25, LHU=26, SB=27, SH=28,
        CALL=29, JR=30, HALT=31, MULH=32, CALLR=33;

    wire [5:0] op = instr[31:26];
    wire [2:0] rd = instr[25:23];
    wire [2:0] ra = instr[22:20];
    wire [2:0] rb = instr[19:17];
    wire [31:0] imm = {{12{instr[19]}},instr[19:0]};
    wire [31:0] seq = pc + 4;
    wire [31:0] a, b, d, base_result;
    wire signed [63:0] product = $signed(a) * $signed(b);
    logic [31:0] value, next_pc;
    logic write, illegal;
    logic [3:0] lanes;
    wire link = op == CALL || op == CALLR;

    register_file #(.WIDTH(32)) regfile(
        .clk(clk), .rst(rst), .reg_write(write && !fault && !rst),
        .rsrc1_addr(ra), .rsrc2_addr(rb), .rbranch_addr(rd),
        .rdest_addr(link ? 3'd7 : rd), .write_data(value),
        .rsrc1_data(a), .rsrc2_data(b), .rbranch_data(d));
    alu #(.WIDTH(32)) base_alu(.a(a), .b(b), .alu_op(op[2:0]),
                              .result(base_result), .zero_flag());

    assign addr = a + imm;
    wire [4:0] shift = {addr[1:0],3'b000};
    wire [31:0] part = rdata >> shift;
    assign wdata = d << shift;
    assign wstrb = (rst || fault) ? 0 : lanes << addr[1:0];
    assign reading = !rst && !fault && (op == LOAD || (op >= LB && op <= LHU));
    assign halted = op == HALT;
    assign result = d; // HALT Rd
    assign fault = illegal || next_pc[1:0] != 0 ||
        ((op == LOAD || op == STORE) && addr[1:0] != 0) ||
        ((op == LH || op == LHU || op == SH) && addr[0]) ||
        ((op == DIV || op == SDIV || op == REM || op == SREM) && b == 0);

    always @* begin
        next_pc = seq;
        value = 0;
        lanes = 0;
        illegal = 0;
        write = 1;
        case (op)
            LI: value = imm;
            ADD,SUB,MUL,DIV,AND_,OR_,XOR_: value = base_result;
            ADDI: value = addr;
            LUI: value = imm << 12;
            SHL: value = a << b[4:0];
            SHR: value = a >> b[4:0];
            SAR: value = $signed(a) >>> b[4:0];
            SLT: value = $signed(a) < $signed(b);
            SLTU: value = a < b;
            SDIV: value = $signed(a) / $signed(b);
            REM: value = a % b;
            SREM: value = $signed(a) % $signed(b);
            MULH: value = product[63:32];
            LOAD: value = rdata;
            LB: value = {{24{part[7]}},part[7:0]};
            LBU: value = part[7:0];
            LH: value = {{16{part[15]}},part[15:0]};
            LHU: value = part[15:0];
            STORE,SB,SH: begin
                write = 0;
                lanes = op == SB ? 1 : op == SH ? 3 : 15;
            end
            JMP,CALL,JR,CALLR: begin
                write = link;
                value = seq;
                next_pc = (op == JR || op == CALLR) ? a : {4'b0,instr[25:0],2'b0};
            end
            BEQ,BNE: begin
                write = 0;
                if ((d == a) == (op == BEQ)) next_pc = seq + (imm << 2);
            end
            HALT: write = 0;
            default: illegal = 1;
        endcase
    end

    always_ff @(posedge clk or posedge rst)
        if (rst) pc <= 0;
        else if (!halted && !fault) pc <= next_pc;
endmodule
