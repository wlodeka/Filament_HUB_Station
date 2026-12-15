FROM python:3.12-slim
ENV PYTHONDONTWRITEBYTECODE=1 PYTHONUNBUFFERED=1
WORKDIR /app
COPY --chmod=0644 requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt \
    && mkdir -m 0755 /data && chown 10001:10001 /data
COPY --chmod=0644 bridge.py ledger.py motion.py ./
USER 10001:10001
RUN python -c "import bridge, ledger, motion"
VOLUME ["/data"]
EXPOSE 8095
CMD ["python", "bridge.py"]
