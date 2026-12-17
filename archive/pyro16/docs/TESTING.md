# Pyro-16 — Test / Derleme Komutları

Bu dosya, her yeni özellik eklendikten sonra o özelliği terminalde nasıl
test edeceğini gösterir. Icarus Verilog (`iverilog`) kurulu olmalı:

```bash
sudo apt-get install -y iverilog
```

---

## 1) Genel RTL Derleme Kontrolü (syntax hatası var mı?)

Her değişiklikten sonra önce bunu çalıştır — hızlı bir "derleniyor mu"
kontrolü, simülasyon yapmaz, sadece sözdizimini/port bağlantılarını doğrular:

```bash
cd pyro/rtl
iverilog -g2012 -o /tmp/pyro.vvp \
    pyro_top.sv pyro_datapath.sv instruction_decoder.sv \
    register_file.sv alu.sv program_counter.sv \
    instruction_memory.sv data_memory.sv
echo "DERLEME OK"
```

Hata verirse `iverilog` çıktısındaki dosya:satır bilgisini takip et.

---

## 2) Assembler ile .pyro -> .hex Derleme

Test etmek istediğin programı `program.pyro` içine yaz, sonra:

```bash
cd pyro
python3 assembler.py
cat program.hex     # üretilen makine kodunu görmek için
```

---

## 3) Tam Sistem Simülasyonu (pyro_top üzerinden)

Aşağıdaki testbench şablonunu `/tmp/sim_tb.sv` olarak kaydet
(register/bellek isimlerini ihtiyacına göre değiştir), sonra derleyip çalıştır.

```bash
cat > /tmp/sim_tb.sv << 'EOF'
`timescale 1ns/1ps
module sim_tb;
    logic clk = 0;
    logic rst;
    logic [7:0]  pc;
    logic [15:0] instr;
    logic [15:0] alu_res;

    pyro_top dut (
        .clk(clk), .rst(rst),
        .current_pc(pc), .current_instr(instr), .alu_result(alu_res)
    );

    always #5 clk = ~clk;

    initial begin
        rst = 1;
        #12 rst = 0;

        // Kaç cycle izlemek istiyorsan "repeat" sayısını değiştir
        repeat (20) begin
            @(posedge clk);
            #1;
            $display("t=%0t PC=%0d instr=%b R1=%0d R2=%0d R3=%0d R4=%0d MEM[10]=%0d",
                $time, pc, instr,
                dut.datapath.regfile.registers[1],
                dut.datapath.regfile.registers[2],
                dut.datapath.regfile.registers[3],
                dut.datapath.regfile.registers[4],
                dut.datapath.dmem.mem[10]);
        end
        $finish;
    end
endmodule
EOF

cd pyro   # program.hex'in olduğu dizin, $readmemb göreceli path kullanıyor!
iverilog -g2012 -o /tmp/sim.vvp /tmp/sim_tb.sv \
    rtl/pyro_top.sv rtl/pyro_datapath.sv rtl/instruction_decoder.sv \
    rtl/register_file.sv rtl/alu.sv rtl/program_counter.sv \
    rtl/instruction_memory.sv rtl/data_memory.sv

vvp /tmp/sim.vvp
```

> ⚠️ ÖNEMLİ: `vvp` komutunu MUTLAKA `program.hex` dosyasının bulunduğu
> `pyro/` dizininden çalıştır. `instruction_memory.sv` içindeki
> `$readmemb("program.hex", memory)` göreceli (relative) path kullanıyor,
> başka dizinden çalıştırırsan "Unable to open program.hex" hatası alırsın.

---

## 4) Var Olan Testbench'leri Çalıştırma (tb/ klasöründeki modül-bazlı testler)

Bunlar tek tek modülleri (decoder, register file, datapath, top) izole
test eder — `program.hex`'e ihtiyaç duymazlar (kendi instruction'larını
kendileri veriyorlar):

```bash
cd pyro

# Instruction Decoder testi
iverilog -g2012 -o /tmp/dec.vvp tb/instruction_decoder_tb.sv rtl/instruction_decoder.sv
vvp /tmp/dec.vvp

# Register File testi
iverilog -g2012 -o /tmp/rf.vvp tb/register_file_tb.sv rtl/register_file.sv
vvp /tmp/rf.vvp

# Datapath testi
iverilog -g2012 -o /tmp/dp.vvp tb/pyro_datapath_tb.sv \
    rtl/pyro_datapath.sv rtl/instruction_decoder.sv rtl/register_file.sv \
    rtl/alu.sv rtl/data_memory.sv
vvp /tmp/dp.vvp

# Tam sistem (pyro_top) testi
iverilog -g2012 -o /tmp/top.vvp tb/pyro_top_tb.sv \
    rtl/pyro_top.sv rtl/pyro_datapath.sv rtl/instruction_decoder.sv \
    rtl/register_file.sv rtl/alu.sv rtl/program_counter.sv \
    rtl/instruction_memory.sv rtl/data_memory.sv
cd pyro && vvp /tmp/top.vvp   # yine program.hex dizininden çalıştırılmalı
```

---

## Özellik Bazlı Test Notları

### JMP / BEQ / BNE (dallanma)
- `program.pyro` içine etiketli bir döngü yaz (örnek: `examples_branch_loop.pyro`)
- Simülasyon çıktısında `PC` değerinin beklediğin gibi ileri/geri atladığını gözlemle
- `R1` gibi bir sayaç register'ının döngü boyunca doğru değiştiğini kontrol et

### LOAD / STORE (bellek erişimi)
- `STORE Rx, [Ry]` sonrası `dmem.mem[<Ry'nin_değeri>]` doğru mu, kontrol et
- Ardından `LOAD Rz, [Ry]` ile aynı veriyi geri okuyup `Rz == Rx` olduğunu doğrula
- Test şablonundaki `MEM[10]` izleme satırını kendi test adresine göre değiştirmeyi unutma

### Bilinen Sınırlama
- Immediate / branch offset alanı 6 bit **işaretli** (aralık: **-32 ile 31 arası**).
  Test programı yazarken bu aralığın dışına çıkma — taşarsa (örn. `LI R1, 42`)
  beklenmedik (negatif) bir değer görürsün, bu bug değil, henüz çözülmemiş
  bir tasarım sınırı (ileride immediate genişletme ile çözülecek).
