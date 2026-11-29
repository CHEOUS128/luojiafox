from pathlib import Path
root=Path(__file__).resolve().parent.parent
source=root.joinpath('tree-candidate/fit_tree_candidate.py').read_text(encoding='utf8')
source=source.replace("OUT=ROOT/'tree-candidate'","OUT=ROOT/'geometry-candidate'")
source=source.replace("names,rows,dropped=cal.read_rows([TRAIN,VALIDATION])", "from geometry_features import EXTRA,augmented_rows\nFEATURES=FEATURES+EXTRA\nnames,rows,dropped=augmented_rows([TRAIN,VALIDATION],FEATURES,cal,OUT)")
source=source.replace('range(8)','range(len(FEATURES))')
source=source.replace('whuga-original-input-inherited-tree-candidate-20261129','whuga-original-input-inherited-geometry-tree-candidate-20261129')
source=source.replace('whuga-eight-feature-tree-validation-research-v1','whuga-thirteen-feature-tree-validation-research-v1')
root.joinpath('geometry-candidate/fit_geometry_candidate.py').write_text(source,encoding='utf8')
