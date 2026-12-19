"""Host HAL/IRQ fault injection, actual mux/CRC; never opens a device or flashes."""
from pathlib import Path
import hashlib
import json
import re
import subprocess

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
BUILD = ROOT / "build/video-forward-host"
COMMS = ROOT / "src/gimbal/application/communication"


def run(args):
    result = subprocess.run([str(a) for a in args], capture_output=True, text=True)
    log.append({"command": [str(a) for a in args], "exit_code": result.returncode,
                "stdout": result.stdout, "stderr": result.stderr})
    (BUILD / "results.json").write_text(json.dumps(log, ensure_ascii=False, indent=2), encoding="utf-8")
    print(result.stdout, end="")
    if result.returncode:
        print(result.stderr)
        raise SystemExit(result.returncode)


BUILD.mkdir(parents=True, exist_ok=True)
(BUILD / "generated").mkdir(exist_ok=True)
irq = (COMMS / "remote_control.c").read_text(encoding="utf-8")
start = irq.index("void USART6_IRQHandler(void)")
opening = irq.index("{", start)
depth = 1
end = opening + 1
while depth:
    if irq[end] == "{": depth += 1
    if irq[end] == "}": depth -= 1
    end += 1
(BUILD / "generated/remote_irq_exact.inc").write_text(irq[start:end], encoding="utf-8")

# The firmware already provided TX DMA init/IRQ. Catch accidental disconnection.
uart = (ROOT / "platform/stm32f407/gimbal/cubemx/Src/usart.c").read_text(encoding="utf-8")
it = (ROOT / "platform/stm32f407/gimbal/cubemx/Src/stm32f4xx_it.c").read_text(encoding="utf-8")
assert "hdma_usart6_tx.Instance = DMA2_Stream6" in uart
assert "__HAL_LINKDMA(uartHandle,hdmatx,hdma_usart6_tx)" in uart
assert "HAL_DMA_IRQHandler(&hdma_usart6_tx)" in it
assert irq.count("VideoForward_TxCompleteFromISR();") == 1
cdc = (ROOT / "platform/stm32f407/gimbal/cubemx/Src/usbd_cdc_if.c").read_text(encoding="utf-8")
assert "usbd_cdc_receive_handle(Buf, (uint16_t)(*Len))" in cdc
assert not re.search(r"memcpy\s*\(\s*Usart_Receive\s*,\s*Buf\s*,\s*40\s*\)", cdc)
paths = [COMMS / x for x in ("video_forward.c", "video_forward.h", "video_usb_mux.c", "video_usb_mux.h", "remote_control.c")]
before = {str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest() for p in paths}
log = []
run(["cmake", "-S", HERE, "-B", BUILD, "-G", "Visual Studio 17 2022", "-A", "Win32"])
run(["cmake", "--build", BUILD, "--config", "Release"])
run(["ctest", "--test-dir", BUILD, "-C", "Release", "--output-on-failure"])
assert before == {str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest() for p in paths}
(BUILD / "source_hashes.json").write_text(json.dumps(before, ensure_ascii=False, indent=2), encoding="utf-8")
print("PASS source hashes stable; host HAL/IRQ model only, no firmware flash or official-link measurement")
