module instruction_memory (
    input  logic [7:0]  addr,        
    output logic [15:0] instruction  
);

    logic [15:0] memory [0:255];

    initial begin
        // Baştan tüm belleği sıfırla, sonra program.hex'i yükle.
        // (Eskiden burada hem elle yazılmış örnek komutlar hem de
        //  $readmemb vardı; $readmemb zaten üzerine yazdığı için
        //  elle yazılanlar ölü kod oluyordu, kaldırıldı.)
        for (int i = 0; i < 256; i++) begin
            memory[i] = 16'h0000;
        end
        $readmemb("program.hex", memory);
    end
    assign instruction = memory[addr];

endmodule