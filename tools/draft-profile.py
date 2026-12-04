"""Gera um rascunho Samsung a partir do relatório de pré-porting."""

import re
import shlex
import sys
from pathlib import Path


def main():
    report = Path(sys.argv[1])
    revision = sys.argv[2]
    identity = dict(
        line.split("=", 1)
        for line in (report / "device/identity.txt").read_text().splitlines()
        if line.startswith("ro.") and "=" in line
    )
    model = identity.get("ro.product.model", "").strip().upper()
    if not re.fullmatch(r"SM-[A-Z0-9]+", model) or not revision.startswith(model[3:]):
        sys.exit(f"Modelo {model or 'desconhecido'} não confirmado para {revision}. "
                 f"O relatório foi preservado em {report}.")

    partitions = (report / "device/partitions.txt").read_text().splitlines()
    blocks = {}
    for line in partitions:
        match = re.search(r"\s(userdata|cache)\s+->\s+/dev/block/([a-zA-Z0-9_]+)$", line)
        if match:
            blocks[match[1]] = match[2]

    # O build fornece kernel, DTB e ramdisk separadamente. Não grave no perfil
    # os caminhos temporários gerados pelo desempacotador.
    extracted = (report / "mkbootimg-args.nul").read_bytes().split(b"\0")
    args = [value.decode() for value in extracted[:-1]]
    if len(args) % 2 or any(not flag.startswith("--") for flag in args[::2]):
        sys.exit(f"Argumentos de boot precisam de revisão manual. Relatório: {report}")
    boot_files = {"--kernel", "--ramdisk", "--dtb"}
    output = report / "profile-draft" / "samsung" / model.lower()
    output.mkdir(parents=True, exist_ok=False)
    profile = [
        "# Rascunho: mantenha fora de devices/ até concluir a revisão.",
        f"samsung_firmware={revision}",
        f"image_name=mongodroid-{model[3:].lower()}.img",
        f"odin_name=Mongodroid_{model}_{revision}_AP.tar",
        "apps=() # Revisar apps compatíveis com este perfil.",
        "arm_flags=() # Definir arquitetura, ABI e toolchain após revisão.",
        "boot_args=(",
    ]
    review = []
    for flag, value in zip(args[::2], args[1::2]):
        if flag in boot_files:
            continue
        if report.name in value and Path(value).is_file():
            review.append(f"- Revisar componente adicional `{flag}`: `{Path(value).name}`.")
            continue
        profile.append(f"  {shlex.quote(flag)} {shlex.quote(value)}")
    profile.append(")")
    (output / "profile.sh").write_text("\n".join(profile) + "\n")

    header = ["#ifndef HELLO_DEVICE_H", "#define HELLO_DEVICE_H", "",
              f'#define HELLO_DEVICE_NAME "Samsung {model}"']
    for partition in ("userdata", "cache"):
        if partition in blocks:
            header.append(f'#define HELLO_{partition.upper()}_BLOCK "{blocks[partition]}"')
        else:
            review.append(f"- Identificar o bloco de `{partition}`.")
    header.extend(["", "/* Revisar framebuffer e backlight antes de compilar. */",
                   "#endif", ""])
    (output / "device.h").write_text("\n".join(header))

    installed = identity.get("ro.bootloader", "")
    notes = [
        f"# Revisão do perfil {model}", "",
        f"- ROM selecionada: `{revision}`; bootloader informado: `{installed or 'desconhecido'}`.",
        f"- ABIs informadas pelo Android: `{identity.get('ro.product.cpu.abilist') or 'desconhecidas'}`.",
        "- Confirmar a revisão de referência e a estratégia de boot do aparelho.",
        "- Definir toolchain/ABI e revisar resolução, brilho e toque.",
        "- Confirmar filesystems, USB e backend de Wi-Fi; criar a receita `setup-rom.sh`.",
        "- Selecionar os apps e testar a imagem antes de ativar o perfil.",
        *review, "",
    ]
    (output / "REVIEW.md").write_text("\n".join(notes))
    print(f"Rascunho de perfil: {output}")


if __name__ == "__main__":
    main()
