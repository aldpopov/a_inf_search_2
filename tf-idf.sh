IDX=4/results/index_tfidf.bidx
BIN=5/search/boolean_search
mkdir -p 5/results/tfidf_examples

# Удачные fuzzy (неполное соответствие, хороший порядок)
$BIN "$IDX" --query 'binary search' --limit 10 | tee 5/results/tfidf_examples/ok_fuzzy_binary_search.txt
$BIN "$IDX" --query 'avl tree rotation' --limit 10 | tee 5/results/tfidf_examples/ok_fuzzy_avl.txt
$BIN "$IDX" --query 'hash table collision' --limit 10 | tee 5/results/tfidf_examples/ok_fuzzy_hash.txt

# Удачные boolean + ранг
$BIN "$IDX" --query 'binary && search' --limit 10 | tee 5/results/tfidf_examples/ok_bool_and.txt
$BIN "$IDX" --query '(tree || graph) && !heap' --limit 10 | tee 5/results/tfidf_examples/ok_bool_complex.txt

# Неудачные / спорные (для разбора в отчёте)
$BIN "$IDX" --query 'the a of' --limit 10 | tee 5/results/tfidf_examples/bad_stopwords.txt
$BIN "$IDX" --query 'java python' --limit 10 | tee 5/results/tfidf_examples/bad_fuzzy_or_noise.txt
$BIN "$IDX" --query 'sort' --limit 10 | tee 5/results/tfidf_examples/bad_too_broad.txt