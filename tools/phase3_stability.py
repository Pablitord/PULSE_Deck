import json, os, time, threading, subprocess, sys
from datetime import datetime
sys.path.insert(0, os.getcwd())
from agent.main import PulseAgent
from agent.serial_transport import SerialTransport

LOG = os.path.join('tools','phase3_stability.jsonl')
REPORT = os.path.join('tools','phase3_stability_report.json')
PORT = 'COM14'
DURATION = 180

messages = []
msg_lock = threading.Lock()

def on_msg(msg):
    with msg_lock:
        messages.append({'ts': datetime.now().astimezone().isoformat(), 'msg': msg})

serial = SerialTransport(preferred_port=PORT, on_message=on_msg)
agent = PulseAgent(serial=serial)
agent.start()

start = time.time()
samples = []
errors = []
ps_cmd = [
    'powershell','-NoProfile','-Command',
    "Get-Process python,python3,opencode,codex,node,esptool -ErrorAction SilentlyContinue | Select-Object Id,ProcessName,WorkingSet64,CPU | ConvertTo-Json -Compress"
]

def sample_resources():
    try:
        r = subprocess.run(ps_cmd, capture_output=True, text=True, timeout=10)
        out = r.stdout.strip()
        if not out:
            return []
        data = json.loads(out)
        if isinstance(data, dict):
            data=[data]
        return data
    except Exception as e:
        return [{'error': str(e)}]

hello_seen = False
hello_deadline = start + 20
while time.time() < hello_deadline:
    with msg_lock:
        hello_seen = any(m['msg'].get('type') == 'hello' for m in messages)
    if hello_seen:
        break
    time.sleep(0.25)

next_sample = 0
while time.time() - start < DURATION:
    now = time.time()
    if now >= next_sample:
        st = serial.status()
        snap = agent.get_snapshot()
        procs = sample_resources()
        total_ws = sum(int(p.get('WorkingSet64',0) or 0) for p in procs if isinstance(p, dict))
        py_ws = sum(int(p.get('WorkingSet64',0) or 0) for p in procs if isinstance(p, dict) and str(p.get('ProcessName','')).lower().startswith('python'))
        with msg_lock:
            rx = len(messages)
            types = {}
            for m in messages:
                t=m['msg'].get('type','?')
                types[t]=types.get(t,0)+1
        sample = {
            't': round(now-start,2),
            'serial': st,
            'agent_codex_status': snap['codex'].get('status'),
            'agent_codex_stale': snap['codex'].get('stale'),
            'agent_opencode_status': snap['opencode'].get('status'),
            'agent_opencode_stale': snap['opencode'].get('stale'),
            'codex_data_present': bool((snap['codex'].get('data') or {}).get('plan')),
            'opencode_session': (((snap['opencode'].get('data') or {}).get('session') or {}).get('id')),
            'opencode_model': (((snap['opencode'].get('data') or {}).get('model') or {}).get('id')),
            'opencode_context_pct': (((snap['opencode'].get('data') or {}).get('context') or {}).get('used_percent')),
            'total_ws_bytes': total_ws,
            'python_ws_bytes': py_ws,
            'proc_count': len([p for p in procs if isinstance(p,dict) and 'Id' in p]),
            'rx_total': rx,
            'rx_types': types,
        }
        samples.append(sample)
        if st.get('last_error'):
            errors.append({'t':sample['t'],'error':st.get('last_error')})
        print(json.dumps({'t':sample['t'],'connected':st.get('connected'),'port':st.get('port'),'rx':rx,'tx':st.get('tx_count'),'rx_types':types,'codex':sample['agent_codex_status'],'opencode':sample['agent_opencode_status'],'py_ws_mb':round(py_ws/1048576,1),'total_ws_mb':round(total_ws/1048576,1)}, ensure_ascii=False), flush=True)
        next_sample = now + 10
    time.sleep(1)

with msg_lock:
    all_msgs = list(messages)
serial_status = serial.status()
snap = agent.get_snapshot()
report = {
    'duration_s': round(time.time()-start,2),
    'hello_seen': hello_seen,
    'first_messages': all_msgs[:10],
    'message_types': {},
    'rx_count_total': len(all_msgs),
    'tx_count_total': serial_status.get('tx_count'),
    'serial_final': serial_status,
    'errors_seen': errors,
    'samples_count': len(samples),
    'codex_final': snap['codex'],
    'opencode_final': snap['opencode'],
    'resource_summary': {
        'python_ws_min_mb': round(min((s['python_ws_bytes'] for s in samples), default=0)/1048576,2),
        'python_ws_max_mb': round(max((s['python_ws_bytes'] for s in samples), default=0)/1048576,2),
        'python_ws_avg_mb': round((sum((s['python_ws_bytes'] for s in samples))/len(samples)/1048576) if samples else 0,2),
        'total_ws_max_mb': round(max((s['total_ws_bytes'] for s in samples), default=0)/1048576,2),
        'proc_count_max': max((s['proc_count'] for s in samples), default=0),
    },
    'last_sample': samples[-1] if samples else None,
}
for m in all_msgs:
    t=m['msg'].get('type','?')
    report['message_types'][t]=report['message_types'].get(t,0)+1
with open(REPORT,'w',encoding='utf-8') as f:
    json.dump(report,f,ensure_ascii=False,indent=2)
with open(LOG,'w',encoding='utf-8') as f:
    for s in samples:
        f.write(json.dumps(s,ensure_ascii=False)+'\n')
print('REPORT_WRITTEN', REPORT, flush=True)
print(json.dumps({'summary': report['resource_summary'], 'hello_seen':hello_seen, 'message_types':report['message_types'], 'rx':report['rx_count_total'], 'tx':report['tx_count_total'], 'serial_final':serial_status, 'errors':len(errors)}, ensure_ascii=False), flush=True)
agent.stop()
print('STABILITY_AGENT_STOPPED', flush=True)
