module tb32 #(parameter FULL=0);
    localparam ROM_WORDS = FULL ? 1048576 : 16384;
    localparam RAM_WORDS = FULL ? 4194304 : 16384;
    logic clk=0, rst=1;
    wire [31:0] pc, addr, wdata, result;
    wire [3:0] wstrb;
    wire reading, halted, fault;
    logic [31:0] rom [0:ROM_WORDS-1], ram [0:RAM_WORDS-1];
    wire [31:0] instr = rom[pc[31:2]];
    wire [31:0] rdata = ram[addr[31:2]];
    pyro32 dut(.*);
    always #5 clk = ~clk;
    integer data_words, count, i, cycles;
    logic [31:0] expected;
    initial begin
        if (!$value$plusargs("words=%d",count) || count > ROM_WORDS ||
            !$value$plusargs("expect=%h",expected)) $fatal(1,"bad image parameters");
        if (!$value$plusargs("data=%d",data_words) || data_words > RAM_WORDS)
            $fatal(1,"bad data image size");
        $readmemh("image.data.hex",ram,0,data_words-1);
        $readmemh("image.hex",rom,0,count-1);
        #12 rst=0;
        for (cycles=0; cycles<(FULL ? 1000000 : 100000); cycles=cycles+1) begin
            @(posedge clk);
            if ($isunknown(pc) || (pc >> 2) >= count) $fatal(1,"bad PC %h",pc);
            if (FULL && $test$plusargs("boot") && fault === 0 &&
                wstrb === 4'hf && addr === 32'hf0000000) begin
                if ($isunknown(wdata) || dut.regfile.registers[6] < 32'he00000 ||
                    dut.regfile.registers[6] > 32'hf00000) $fatal(1,"bad boot state");
                $display("boot console write pc=%h cycles=%0d",pc,cycles);
                $finish;
            end
            if (fault === 1 && $test$plusargs("fault") && wstrb === 0 && !reading)
                $finish;
            if (fault !== 0) $fatal(1,"fault at %h: %h",pc,instr);
            if (halted) begin
                if ($test$plusargs("boot")) $fatal(1,"halt before MMIO");
                if ($test$plusargs("fault") || result !== expected)
                    $fatal(1,"got %h expected %h",result,expected);
                $display("result=%h cycles=%0d",result,cycles);
                $finish;
            end
            if ((reading || |wstrb) && ($isunknown(addr) || addr >= RAM_WORDS*4))
                $fatal(1,"bad data address %h",addr);
            for (i=0;i<4;i=i+1)
                if (wstrb[i]) ram[addr[31:2]][8*i+:8] <= wdata[8*i+:8];
        end
        $fatal(1,"timeout");
    end
endmodule
