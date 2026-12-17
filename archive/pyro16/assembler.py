import sys

OPCODES = {
    "LI":  "0000",
    "ADD": "0001",
    "SUB": "0010",
    "MUL": "0011",
    "DIV": "0100",
    "AND": "0101",
    "OR":  "0110",
    "XOR": "0111",
    "JMP": "1000",
    "BEQ": "1001",
    "BNE": "1010",
    "LOAD":  "1011",
    "STORE": "1100"
}

REGISTERS = {
    "R0": "000", "R1": "001", "R2": "010", "R3": "011",
    "R4": "100", "R5": "101", "R6": "110", "R7": "111"
}

def assemble_line(line, addr, labels):
    line = line.split("//")[0].strip()
    if not line:
        return None

    tokens = line.replace(",", " ").split()
    op = tokens[0].upper()

    if op not in OPCODES:
        raise ValueError(f"Bilinmeyen komut: {op}")

    opcode = OPCODES[op]

    if op == "LI":
        rdest = REGISTERS[tokens[1].upper()]
        imm = int(tokens[2])
        imm_bin = format(imm & 0x3F, '06b')
        return f"{opcode}_{rdest}_000_{imm_bin}"

    elif op == "JMP":
        # JMP hedef_etiket  veya  JMP hedef_adres(sayı)
        target = labels[tokens[1]] if tokens[1] in labels else int(tokens[1])
        addr_bin = format(target & 0xFF, '08b')
        return f"{opcode}_0000_{addr_bin}"

    elif op in ("BEQ", "BNE"):
        # BEQ Rs1, Rs2, hedef_etiket   -> offset = hedef - (bu_komutun_adresi + 1)
        rs1 = REGISTERS[tokens[1].upper()]
        rs2 = REGISTERS[tokens[2].upper()]
        target = labels[tokens[3]] if tokens[3] in labels else int(tokens[3])
        offset = target - (addr + 1)
        offset_bin = format(offset & 0x3F, '06b')
        return f"{opcode}_{rs1}_{rs2}_{offset_bin}"

    elif op in ("LOAD", "STORE"):
        # LOAD Rdest, [Rbase]   veya   STORE Rdata, [Rbase]
        reg_field  = REGISTERS[tokens[1].upper()]
        base_token = tokens[2].strip("[]").upper()
        base_reg   = REGISTERS[base_token]
        return f"{opcode}_{reg_field}_{base_reg}_000000"

    else:
        rdest = REGISTERS[tokens[1].upper()]
        rsrc1 = REGISTERS[tokens[2].upper()]
        rsrc2 = REGISTERS[tokens[3].upper()]
        return f"{opcode}_{rdest}_{rsrc1}_{rsrc2}_000"


def main():
    input_file = "program.pyro"
    output_file = "program.hex"

    try:
        with open(input_file, "r") as f:
            raw_lines = f.readlines()

        # --- 1. GEÇİŞ: Etiketleri (labels) topla ---
        # "loop:" gibi satırlar bir komut adresi üretmez, sadece o anki
        # komut adresini isimlendirir.
        labels = {}
        instr_addr = 0
        cleaned_lines = []
        for raw in raw_lines:
            line = raw.split("//")[0].strip()
            if not line:
                continue
            if line.endswith(":"):
                labels[line[:-1]] = instr_addr
                continue
            cleaned_lines.append(line)
            instr_addr += 1

        # --- 2. GEÇİŞ: Komutları makine koduna çevir ---
        binary_lines = []
        for addr, line in enumerate(cleaned_lines):
            assembled = assemble_line(line, addr, labels)
            if assembled:
                binary_lines.append(assembled)

        with open(output_file, "w") as f:
            for b in binary_lines:
                f.write(b + "\n")

        print(f"[BAŞARILI] '{input_file}' başarıyla derlendi -> '{output_file}'")

    except FileNotFoundError:
        print(f"[HATA] '{input_file}' dosyası bulunamadı!")

if __name__ == "__main__":
    main()