SELECT
  UNNEST(hashtags) as key0,
  COUNT(*) AS val
FROM
  ##TAB##
GROUP BY
  key0
ORDER BY
  val DESC
LIMIT
  227
