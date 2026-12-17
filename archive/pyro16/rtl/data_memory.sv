module data_memory (
    input  logic        clk,
    input  logic        mem_write,   // 1 ise write_data, addr adresine yazılır
    input  logic [7:0]  addr,        // Okunacak/yazılacak adres (0-255)
    input  logic [15:0] write_data,  // STORE'da yazılacak veri

    output logic [15:0] read_data    // LOAD'da okunan veri (kombinasyonel)
);

    logic [15:0] mem [0:255];

    integer i;
    initial begin
        for (i = 0; i < 256; i = i + 1) begin
            mem[i] = 16'h0000;
        end
    end

    // Okuma kombinasyonel: LOAD komutu aynı cycle içinde veriyi görebilsin.
    assign read_data = mem[addr];

    // Yazma ardışıl: gerçek RAM davranışı, saat kenarında yazılır.
    always_ff @(posedge clk) begin
        if (mem_write) begin
            mem[addr] <= write_data;
        end
    end

endmodule
