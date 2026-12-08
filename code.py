import os
import base64
import io
import time
import threading
from datetime import datetime
from pathlib import Path
import cv2
import joblib
import numpy as np
from flask import Flask, jsonify, render_template, request
#from dotenv import load_dotenv

BASE_DIR=Path(__file__).resolve().parent

MODEL_DIR = BASE_DIR/"models"




app = Flask(__name__)
app.config["MAX_CONTENT_LENGTH"] = 8 * 1024 * 1024

# -------------------------------------------------------------------
# Configuration
# -------------------------------------------------------------------
ROBOFLOW_API_KEY = "bWPsfL8FUTxeuoWyIiu4"
ROBOFLOW_API_URL ="https://serverless.roboflow.com"
ROBOFLOW_MODEL_ID = "underwater-garbage-detection-d4dnn/1"
GARBAGE_CONFIDENCE = 0.40

model = joblib.load(MODEL_DIR / "best_model.pkl")
scaler = joblib.load(MODEL_DIR / "scaler.pkl")
label_encoder = joblib.load(MODEL_DIR/ "label_encoder.pkl")

# The supplied training program defines Normal as:
# PH < 7 AND Trub < 2500 AND Temperature < 29.06 °C.
# NORMAL_RULE = lambda ph, turb, temp: (
#     ph < 7.0 and turb < 2500 and temp < 29.06
# )

state = {
    "ph": None,
    "turbidity": None,
    "temperature": None,
    "water_quality": "Waiting",
    "water_confidence": None,
    "garbage_detected": False,
    "garbage_count": 0,
    "garbage_predictions": [],
    "last_camera_update": None,
    "last_sensor_update": None,
    "alarm": False,
}

state_lock = threading.Lock()





def predict_water_quality(ph, turbidity, temperature):
    """Use supplied trained model when available; otherwise use supplied rule."""
    if model is not None and scaler is not None and label_encoder is not None:
        try:
            X = np.array([[float(ph), float(turbidity), float(temperature)]], dtype=float)
            Xs = scaler.transform(X)
            pred = model.predict(Xs)[0]
            label = str(label_encoder.inverse_transform([pred])[0]).title()

            confidence = None
            if hasattr(model, "predict_proba"):
                confidence = float(np.max(model.predict_proba(Xs)[0]) * 100)

            return label, confidence, "ML model"
        except Exception:
            pass

    #label = "Normal" if NORMAL_RULE(float(ph), float(turbidity), float(temperature)) else "Abnormal"
    return label, 100.0, "supplied rule"


def run_garbage_detection(image_bytes):
    """Run Roboflow inference on one browser camera frame."""
    print("Under Development")


@app.route("/")
def index():
    return render_template("dashboard.html")


@app.get("/api/status")
def api_status():
    with state_lock:
        return jsonify({
            **state,
            
            
            "timestamp": datetime.now().isoformat(timespec="seconds"),
        })


@app.post("/api/sensor-data")
def sensor_data():
    data = request.get_json(silent=True) or {}

    try:
        ph = float(data["ph"])
        turbidity = float(data["turbidity"])
        temperature = float(data["temperature"])
    except (KeyError, TypeError, ValueError):
        return jsonify({"success": False, "error": "Expected numeric ph, turbidity and temperature."}), 400

    label, confidence, source = predict_water_quality(ph, turbidity, temperature)

    with state_lock:
        state["ph"] = round(ph, 2)
        state["turbidity"] = round(turbidity, 2)
        state["temperature"] = round(temperature, 2)
        state["water_quality"] = label
        state["water_confidence"] = confidence
        state["last_sensor_update"] = datetime.now().isoformat(timespec="seconds")

    return jsonify({
        "success": True,
        "water_quality": label,
        "confidence": confidence,
        "prediction_source": source,
    })


@app.post("/api/detect-garbage")
def detect_garbage():
    if "frame" not in request.files:
        return jsonify({"success": False, "error": "No frame uploaded."}), 400

    image_bytes = request.files["frame"].read()
    result = run_garbage_detection(image_bytes)

    with state_lock:
        state["garbage_detected"] = result["garbage_detected"]
        state["garbage_count"] = result["count"]
        state["garbage_predictions"] = result["predictions"]
        state["alarm"] = result["garbage_detected"]
        state["last_camera_update"] = datetime.now().isoformat(timespec="seconds")

    return jsonify({"success": True, **result})


@app.get("/health")
def health():
    return jsonify({"status": "ok", "time": time.time()})


if __name__ == "__main__":
    host = "0.0.0.0"
    port = "5000"
    app.run(host=host, port=port, debug=False, threaded=True)

