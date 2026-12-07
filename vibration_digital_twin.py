#!/usr/bin/env python3
"""Vibration Digital Twin: normal-baseline anomaly scoring.
Usage: python vibration_digital_twin.py input.csv [output.csv]
Requires pandas and numpy. The config JSON must be beside this script.
"""
import sys, json
from pathlib import Path
import pandas as pd

HERE=Path(__file__).resolve().parent
CFG=json.loads((HERE/'vibration_digital_twin_config.json').read_text(encoding='utf-8'))
FEATURES=CFG['features']

def score(df):
    missing=[c for c in FEATURES if c not in df.columns]
    if missing:
        raise ValueError(f'Missing required feature columns: {missing}')
    out=df.copy()
    zcols=[]
    exceeded=[]
    for f in FEATURES:
        b=CFG['normal_baseline'][f]
        zcol=f+'_zscore'
        out[zcol]=(pd.to_numeric(out[f],errors='coerce')-b['mean'])/b['std']
        zcols.append(zcol)
        exceeded.append(pd.to_numeric(out[f],errors='coerce')>b['upper_limit_3sigma'])
    out['max_zscore']=out[zcols].max(axis=1)
    flags=pd.concat(exceeded,axis=1)
    out['exceeded_features']=flags.apply(lambda row:';'.join([FEATURES[i] for i,v in enumerate(row) if bool(v)]),axis=1)
    out['twin_status']=flags.any(axis=1).map({True:'ANOMALY',False:'NORMAL'})
    return out

if __name__=='__main__':
    if len(sys.argv)<2:
        raise SystemExit('Usage: python vibration_digital_twin.py input.csv [output.csv]')
    source=Path(sys.argv[1])
    target=Path(sys.argv[2]) if len(sys.argv)>2 else source.with_name(source.stem+'_twin_scored.csv')
    result=score(pd.read_csv(source))
    result.to_csv(target,index=False)
    print(result[['twin_status','max_zscore','exceeded_features']].to_string(index=False))
    print(f'Wrote: {target}')
