"""Generate the fixed-point ECO bandpass before 4 kHz to 2 kHz decimation."""
from pathlib import Path
import json
import numpy as np
from scipy import signal, optimize

root = Path(__file__).resolve().parents[1]
n = 321
def design(edges):
    return signal.firwin(n, edges, pass_zero=False, window=('kaiser', 7.86), fs=4000)
def residual(edges):
    _, h = signal.freqz(design(edges), worN=[200, 940], fs=4000)
    return 20 * np.log10(abs(h)) + 3
result = optimize.root(residual, [194, 946])
assert result.success
q30 = np.rint(design(result.x) * 2**30).astype(np.int64)
freq = np.linspace(0, 2000, 100001)
_, h = signal.freqz(q30 / 2**30, worN=freq, fs=4000)
db = 20 * np.log10(np.maximum(abs(h), 1e-14))
metrics = {str(f): float(np.interp(f, freq, db)) for f in [0, 40, 100, 200, 500, 800, 940, 1000, 1060, 1500]}
metrics['stopband_max_db_1000_2000'] = float(db[freq >= 1000].max())
metrics['low_stopband_max_db_0_40'] = float(db[freq <= 40].max())
metrics['group_delay_ms'] = (n-1)/2/4000*1000
metrics['q30_l1_gain'] = float(np.sum(abs(q30)) / 2**30)
assert abs(metrics['200'] + 3) < .001
assert abs(metrics['940'] + 3) < .001
assert metrics['stopband_max_db_1000_2000'] < -60
assert metrics['low_stopband_max_db_0_40'] < -60
assert np.sum(abs(q30)) * 32768 < 2**63
header = '''/* ECO microphone bandpass: 4 kHz -> 2 kHz, 321 taps, Q30.
 * -3 dB at 200 and 940 Hz; >=60 dB rejection at/above 1 kHz.
 * Kaiser beta=7.86; 40 ms group delay. Runs after the 48k->4k FIR.
 * Generated and verified by docs/design_eco_filter.py (NumPy/SciPy).
 */
#ifndef BOARD_AUDIO_ECO_FILTER_H_
#define BOARD_AUDIO_ECO_FILTER_H_
#include <stdint.h>
#define ECO_FIR_TAPS 321
static const int32_t eco_fir_q30[ECO_FIR_TAPS] = {
'''
header += '\n'.join('  ' + ', '.join(str(v) for v in q30[i:i+8]) + ',' for i in range(0, n, 8))
header += '\n};\n#endif\n'
target = root/'src/modules/board_audio_eco_filter.h'
target.write_text(header, encoding='utf-8')
(root/'docs/eco_filter_metrics.json').write_text(json.dumps(metrics, indent=2), encoding='utf-8')
print(json.dumps(metrics, indent=2))
