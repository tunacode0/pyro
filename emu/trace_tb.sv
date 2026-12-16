// Differential-test bench for the unmodified pyro32.sv. Same memories and
// per-cycle checks as pyro32/tb.sv (64 KiB ROM and RAM, RAM X until written),
// but it writes a trace in pyro32emu's format instead of asserting:
//   <pc> <instr> <r1>..<r7> [R <addr>] [W <addr> <wstrb> <wdata>]
// Registers are sampled before the instruction commits. A final line gives
// HALT <result> | FAULT <pc> <instr> | FETCH <pc> | BUSERR <addr> | TIMEOUT,
// followed by the cycle count as tb.sv counts it.
// Reads dut.regfile.registers, so it depends on those two internal names.
module trace_tb;
    logic clk=0, rst=1;
    wire [31:0] pc, addr, wdata, result;
    wire [3:0] wstrb;
    wire reading, halted, fault;
    logic [31:0] rom [0:16383], ram [0:16383];
    wire [31:0] instr = rom[pc[15:2]];
    wire [31:0] rdata = ram[addr[15:2]];
    pyro32 dut(.*);
    always #5 clk = ~clk;
    integer count, limit, cycles, i, fd;
    logic done = 0;
    string image, trace, init_file;
    integer data_words;
    initial begin
        if (!$value$plusargs("image=%s", image) || !$value$plusargs("trace=%s", trace) ||
            !$value$plusargs("words=%d", count) || count > 16384)
            $fatal(1, "need +image= +trace= +words=");
        if (!$value$plusargs("limit=%d", limit)) limit = 100000;
        if ($test$plusargs("zero")) for (i=0; i<16384; i=i+1) ram[i] = 0;
        if ($value$plusargs("init=%s", init_file)) begin
            if (!$value$plusargs("data=%d", data_words) || data_words > 16384)
                $fatal(1, "bad data size");
            $readmemh(init_file, ram, 0, data_words-1);
        end
        $readmemh(image, rom, 0, count-1);
        fd = $fopen(trace, "w");
        #12 rst = 0;
        for (cycles=0; cycles<limit && !done; cycles=cycles+1) begin
            @(posedge clk);
            if ($isunknown(pc) || (pc >> 2) >= count) begin
                $fdisplay(fd, "FETCH %h %0d", pc, cycles);
                done = 1;
            end else begin
                $fwrite(fd, "%h %h", pc, instr);
                for (i=1; i<8; i=i+1) $fwrite(fd, " %h", dut.regfile.registers[i]);
                if (reading) $fwrite(fd, " R %h", addr);
                if (|wstrb) $fwrite(fd, " W %h %h %h", addr, wstrb, wdata);
                $fwrite(fd, "\n");
                if (fault !== 0) begin
                    $fdisplay(fd, "FAULT %h %h %0d", pc, instr, cycles);
                    done = 1;
                end else if (halted) begin
                    $fdisplay(fd, "HALT %h %0d", result, cycles);
                    done = 1;
                end else if ((reading || |wstrb) && ($isunknown(addr) || addr >= 65536)) begin
                    $fdisplay(fd, "BUSERR %h %0d", addr, cycles);
                    done = 1;
                end else
                    for (i=0; i<4; i=i+1)
                        if (wstrb[i]) ram[addr[15:2]][8*i+:8] <= wdata[8*i+:8];
            end
        end
        if (!done) $fdisplay(fd, "TIMEOUT %0d", limit);
        $fclose(fd);
        $finish;
    end
endmodule
