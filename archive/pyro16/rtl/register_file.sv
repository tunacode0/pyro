module register_file (
    input  logic        clk,         // Saat sinyali (Yazma işlemi saat tetiklemesiyle olur)
    input  logic        rst,         // Reset sinyali (Sıfırlama)
    input  logic        reg_write,   // Yazma izni sinyali (1 ise Rdest'e yazar)
    
    input  logic [2:0]  rsrc1_addr,  // Okunacak 1. Yazmaç Adresi (0-7)
    input  logic [2:0]  rsrc2_addr,  // Okunacak 2. Yazmaç Adresi (0-7)
    input  logic [2:0]  rdest_addr,  // Yazılacak Hedef Yazmaç Adresi (0-7)
    input  logic [2:0]  rbranch_addr,// Branch komutlarında 1. kaynağı okumak için 3. port (rdest alanı reuse edilir)
    
    input  logic [15:0] write_data,  // Hedef yazmaca yazılacak 16-bitlik veri
    
    output logic [15:0] rsrc1_data,  // 1. Yazmaçtan okunan 16-bitlik veri
    output logic [15:0] rsrc2_data,  // 2. Yazmaçtan okunan 16-bitlik veri
    output logic [15:0] rbranch_data // Branch karşılaştırması için okunan veri
);

    // 8 Adet 16-bitlik Yazmaç Dizisi (R0 - R7)
    logic [15:0] registers [7:0];

    // --- OKUMA İŞLEMİ (Kombinasyonel - Anında okur) ---
    // Eğer R0 okunuyorsa her zaman 0 ver, değilse dizideki değeri ver.
    assign rsrc1_data   = (rsrc1_addr   == 3'b000) ? 16'h0000 : registers[rsrc1_addr];
    assign rsrc2_data   = (rsrc2_addr   == 3'b000) ? 16'h0000 : registers[rsrc2_addr];
    assign rbranch_data = (rbranch_addr == 3'b000) ? 16'h0000 : registers[rbranch_addr];

    // --- YAZMA İŞLEMİ (Ardışıl - Saat yükselen kenarında çalışır) ---
    integer i;
    always_ff @(posedge clk or posedge rst) begin
        if (rst) begin
            // Reset geldiğinde tüm yazmaçları sıfırla
            for (i = 0; i < 8; i = i + 1) begin
                registers[i] <= 16'h0000;
            end
        end 
        else if (reg_write && (rdest_addr != 3'b000)) begin
            // Yazma izni varsa ve hedef R0 DEĞİLSE veriyi yaz!
            registers[rdest_addr] <= write_data;
        end
    end

endmodule