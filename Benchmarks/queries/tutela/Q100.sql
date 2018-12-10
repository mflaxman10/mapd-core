SELECT
  DeviceManufacturer as key0,
  AVG(QOSDeltaTransmittedBytes) AS x,
  AVG(QOSDeltaReceivedBytes) AS y,
  COUNT(*) AS size,
  COUNT(*) AS countval
FROM
  ##TAB##
WHERE
  (
    (
      ConnectionStart >= CAST('2016-07-23 00:00:00' AS TIMESTAMP(0))
      AND ConnectionStart < CAST('2016-08-19 00:00:00' AS TIMESTAMP(0))
    )
  )
  AND QOSDeltaTransmittedBytes IS NOT NULL
  AND QOSDeltaReceivedBytes IS NOT NULL
GROUP BY
  key0
ORDER BY
  countval DESC
LIMIT
  30
