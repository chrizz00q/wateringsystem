// API base URL
const getBaseURL = () => {
  if (window.location.hostname === 'smartwatering.local') {
    return 'http://smartwatering.local';
  }
  return `http://${window.location.hostname}`;
};

// API calls
const api = {
  async getStatus() {
    try {
      const response = await fetch(`${getBaseURL()}/api/status`);
      return await response.json();
    } catch (error) {
      console.error('API Error:', error);
      return null;
    }
  },

  async controlPump(action, liquidType = 'water', duration = 5, durationUnit = 'minutes') {
    try {
      const response = await fetch(`${getBaseURL()}/api/control`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ action, liquidType, duration, durationUnit })
      });
      return await response.json();
    } catch (error) {
      console.error('API Error:', error);
      return { error: 'Connection failed' };
    }
  },

  async setAutoMode(enabled) {
    try {
      const response = await fetch(`${getBaseURL()}/api/auto-mode`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ enabled })
      });
      return await response.json();
    } catch (error) {
      console.error('API Error:', error);
      return { error: 'Connection failed' };
    }
  },

  async getSettings() {
    try {
      const response = await fetch(`${getBaseURL()}/api/settings`);
      return await response.json();
    } catch (error) {
      console.error('API Error:', error);
      return null;
    }
  },

  async updateSettings(settings) {
    try {
      const response = await fetch(`${getBaseURL()}/api/settings`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(settings)
      });
      return await response.json();
    } catch (error) {
      console.error('API Error:', error);
      return { error: 'Connection failed' };
    }
  },

  async getHistory() {
    try {
      const response = await fetch(`${getBaseURL()}/api/history`);
      if (!response.ok) {
        throw new Error(`HTTP error! status: ${response.status}`);
      }
      const historyData = await response.json();
      
      // Validate that we got an array
      if (!Array.isArray(historyData)) {
        console.warn('History API did not return an array:', historyData);
        return [];
      }
      
      return historyData;
    } catch (error) {
      console.error('API Error fetching history:', error);
      return [];
    }
  },

  async getSchedules() {
    try {
      const response = await fetch(`${getBaseURL()}/api/schedules`);
      return await response.json();
    } catch (error) {
      console.error('API Error:', error);
      return [];
    }
  },

  async addSchedule(schedule) {
    try {
      const response = await fetch(`${getBaseURL()}/api/schedules`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(schedule)
      });
      return await response.json();
    } catch (error) {
      console.error('API Error:', error);
      return { error: 'Connection failed' };
    }
  },

  async updateSchedule(schedule) {
    try {
      const response = await fetch(`${getBaseURL()}/api/schedules`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(schedule)
      });
      return await response.json();
    } catch (error) {
      console.error('API Error:', error);
      return { error: 'Connection failed' };
    }
  },

  async deleteSchedule(id) {
    try {
      const response = await fetch(`${getBaseURL()}/api/schedules?id=${id}`, {
        method: 'DELETE'
      });
      return await response.json();
    } catch (error) {
      console.error('API Error:', error);
      return { error: 'Connection failed' };
    }
  }
};

// Countdown variables
let countdownInterval = null;
let remainingTime = 0;
let currentWateringType = '';
let currentDurationUnit = 'minutes';

// Real-time dashboard updates
let updateInterval;

// Real-time watering counter
let todaysWateringCount = 0;
let weeklyWateringCount = 0;

// localStorage keys
const STORAGE_KEYS = {
  LAST_WATERED: 'lastWatered',
  LAST_FERTILIZED: 'lastFertilized',
  SCHEDULES: 'schedules',
  SETTINGS: 'settings'
};

// localStorage utility functions
const storage = {
  // Save data to localStorage
  set(key, data) {
    try {
      localStorage.setItem(key, JSON.stringify(data));
      return true;
    } catch (error) {
      console.error('Error saving to localStorage:', error);
      return false;
    }
  },

  // Get data from localStorage
  get(key, defaultValue = null) {
    try {
      const item = localStorage.getItem(key);
      return item ? JSON.parse(item) : defaultValue;
    } catch (error) {
      console.error('Error reading from localStorage:', error);
      return defaultValue;
    }
  },

  // Remove data from localStorage
  remove(key) {
    try {
      localStorage.removeItem(key);
      return true;
    } catch (error) {
      console.error('Error removing from localStorage:', error);
      return false;
    }
  }
};

function startRealTimeUpdates() {
  updateDashboard();
  updateInterval = setInterval(updateDashboard, 1000); // Update every second for countdown
}

// Manual controls
function setupManualControls() {
  const selWater = document.getElementById('selWater');
  const selFert = document.getElementById('selFert');
  const startBtn = document.getElementById('startBtn');
  const stopBtn = document.getElementById('stopBtn');
  const autoToggle = document.getElementById('autoToggle');
  const durationSlider = document.getElementById('durationSlider');
  const durationValue = document.getElementById('durationValue');
  const durationUnitSelect = document.getElementById('durationUnit');
  const countdownContainer = document.getElementById('countdownContainer');
  const countdownDisplay = document.getElementById('countdown');

  // Duration slider
  if (durationSlider && durationValue) {
    durationSlider.addEventListener('input', function() {
      updateDurationDisplay();
    });
  }

  // Duration unit selector
  if (durationUnitSelect) {
    durationUnitSelect.addEventListener('change', function() {
      updateDurationDisplay();
      updateSliderRange();
    });
  }

  function updateDurationDisplay() {
    const duration = durationSlider ? parseInt(durationSlider.value) : 5;
    const unit = durationUnitSelect ? durationUnitSelect.value : 'minutes';
    if (durationValue) {
      durationValue.textContent = duration + ' ' + (unit === 'seconds' ? 'sec' : 'min');
    }
  }

  function updateSliderRange() {
    if (!durationSlider) return;
    const unit = durationUnitSelect ? durationUnitSelect.value : 'minutes';
    
    if (unit === 'seconds') {
      durationSlider.min = 1;
      durationSlider.max = 300; // 5 minutes in seconds
      durationSlider.value = Math.min(parseInt(durationSlider.value), 300);
    } else {
      durationSlider.min = 1;
      durationSlider.max = 60; // 60 minutes
      durationSlider.value = Math.min(parseInt(durationSlider.value), 60);
    }
    updateDurationDisplay();
  }

  if (selWater && selFert) {
    selWater.addEventListener('click', () => {
      selWater.classList.add('active');
      selFert.classList.remove('active');
      if (startBtn) startBtn.style.background = '#1e6ef5';
    });

    selFert.addEventListener('click', () => {
      selFert.classList.add('active');
      selWater.classList.remove('active');
      if (startBtn) startBtn.style.background = '#10b981';
    });
  }

  // Start watering
  if (startBtn) {
    startBtn.addEventListener('click', async () => {
      const selected = document.querySelector('.segmented .active').id === 'selWater' ? 'water' : 'fertilizer';
      const duration = durationSlider ? parseInt(durationSlider.value) : 5;
      const durationUnit = durationUnitSelect ? durationUnitSelect.value : 'minutes';
      
      startBtn.textContent = 'Starting...';
      startBtn.disabled = true;

      const result = await api.controlPump('start', selected, duration, durationUnit);
      
      if (!result.error) {
        // Start countdown
        startCountdown(duration, durationUnit, selected);
        
        // Increment real-time counters
        incrementWateringCounters();
        
        const now = new Date().toISOString();
        
        // Save to localStorage based on type
        if (selected === 'water') {
          storage.set(STORAGE_KEYS.LAST_WATERED, now);
          const lastWaterEl = document.getElementById('lastWater');
          if (lastWaterEl) lastWaterEl.textContent = new Date(now).toLocaleString();
        } else {
          storage.set(STORAGE_KEYS.LAST_FERTILIZED, now);
          const lastFertEl = document.getElementById('lastFert');
          if (lastFertEl) lastFertEl.textContent = new Date(now).toLocaleString();
        }
        
        // Show countdown, hide start button
        startBtn.style.display = 'none';
        if (countdownContainer) countdownContainer.style.display = 'block';
        
      } else {
        alert('Failed to connect to watering system');
        startBtn.textContent = 'Start Watering';
        startBtn.disabled = false;
      }
    });
  }

  // Stop watering
  if (stopBtn) {
    stopBtn.addEventListener('click', async () => {
      const result = await api.controlPump('stop');
      if (!result.error) {
        stopCountdown();
      } else {
        alert('Failed to stop watering');
      }
    });
  }

  if (autoToggle) {
    autoToggle.addEventListener('click', async () => {
      const currentText = autoToggle.textContent;
      const newMode = currentText === 'Disable';
      
      const result = await api.setAutoMode(newMode);
      if (!result.error) {
        autoToggle.textContent = newMode ? 'Enable' : 'Disable';
      } else {
        alert('Failed to update auto mode');
      }
    });
  }

  // Initialize display
  updateDurationDisplay();
}

// Countdown functions
function startCountdown(duration, unit, type) {
  if (unit === 'minutes') {
    remainingTime = duration * 60; // Convert to seconds
  } else {
    remainingTime = duration; // Already in seconds
  }
  currentWateringType = type;
  currentDurationUnit = unit;
  
  // Save countdown state to localStorage
  storage.set('countdownState', {
    remainingTime,
    currentWateringType,
    currentDurationUnit,
    startTime: Date.now()
  });
  
  updateCountdownDisplay();
  
  // Update countdown every second
  countdownInterval = setInterval(() => {
    remainingTime--;
    updateCountdownDisplay();
    
    // Update localStorage
    const prev = storage.get('countdownState') || {};
    storage.set('countdownState', {
      remainingTime,
      currentWateringType,
      currentDurationUnit,
      startTime: prev.startTime || Date.now()
    });
    
    if (remainingTime <= 0) {
      stopCountdown();
    }
  }, 1000);
}

function stopCountdown() {
  if (countdownInterval) {
    clearInterval(countdownInterval);
    countdownInterval = null;
  }
  
  // Remove countdown state from localStorage
  storage.remove('countdownState');
  
  // Reset UI
  const startBtn = document.getElementById('startBtn');
  const countdownContainer = document.getElementById('countdownContainer');
  
  if (startBtn) {
    startBtn.style.display = 'block';
    startBtn.textContent = 'Start Watering';
    startBtn.disabled = false;
  }
  
  if (countdownContainer) {
    countdownContainer.style.display = 'none';
  }
  
  remainingTime = 0;
  currentWateringType = '';
  currentDurationUnit = 'minutes';
}

// Check for active countdown on page load
function checkPersistedCountdown() {
  const countdownState = storage.get('countdownState');
  if (countdownState && countdownState.remainingTime > 0) {
    const elapsed = Math.floor((Date.now() - countdownState.startTime) / 1000);
    remainingTime = Math.max(0, countdownState.remainingTime - elapsed);
    currentWateringType = countdownState.currentWateringType;
    currentDurationUnit = countdownState.currentDurationUnit;
    
    if (remainingTime > 0) {
      // Resume countdown
      const startBtn = document.getElementById('startBtn');
      const countdownContainer = document.getElementById('countdownContainer');
      
      if (startBtn) startBtn.style.display = 'none';
      if (countdownContainer) countdownContainer.style.display = 'block';
      
      updateCountdownDisplay();
      
      countdownInterval = setInterval(() => {
        remainingTime--;
        updateCountdownDisplay();
        
        storage.set('countdownState', {
          remainingTime,
          currentWateringType,
          currentDurationUnit,
          startTime: countdownState.startTime
        });
        
        if (remainingTime <= 0) {
          stopCountdown();
        }
      }, 1000);
    } else {
      // Countdown finished while page was closed
      stopCountdown();
    }
  }
}

// Load and display saved last watered/fertilized times
function loadSavedTimes() {
  // Load last watered time
  const lastWatered = storage.get(STORAGE_KEYS.LAST_WATERED);
  const lastWaterEl = document.getElementById('lastWater');
  if (lastWaterEl && lastWatered) {
    lastWaterEl.textContent = new Date(lastWatered).toLocaleString();
  }

  // Load last fertilized time
  const lastFertilized = storage.get(STORAGE_KEYS.LAST_FERTILIZED);
  const lastFertEl = document.getElementById('lastFert');
  if (lastFertEl && lastFertilized) {
    lastFertEl.textContent = new Date(lastFertilized).toLocaleString();
  }
}

// Countdown display update
function updateCountdownDisplay() {
  const countdownDisplay = document.getElementById('countdown');
  if (!countdownDisplay) return;
  
  if (remainingTime < 60) {
    // Show only seconds when less than a minute
    countdownDisplay.textContent = `${remainingTime}s`;
  } else {
    const minutes = Math.floor(remainingTime / 60);
    const seconds = remainingTime % 60;
    countdownDisplay.textContent = `${minutes.toString().padStart(2, '0')}:${seconds.toString().padStart(2, '0')}`;
  }
  
  // Update button text based on watering type
  const stopBtn = document.getElementById('stopBtn');
  if (stopBtn) {
    const typeText = currentWateringType === 'water' ? 'Watering' : 'Fertilizing';
    stopBtn.textContent = `Stop ${typeText}`;
  }
}

async function updateDashboard() {
  const status = await api.getStatus();
  if (!status) return;

  // Update moisture values
  const moistureValEl = document.getElementById('moistureVal');
  const fertValEl = document.getElementById('fertVal');
  const moistBar = document.getElementById('moistBar');
  const fertBar = document.getElementById('fertBar');

  if (moistureValEl) moistureValEl.textContent = status.moisturePercent + '%';
  if (fertValEl) fertValEl.textContent = (100 - status.moisturePercent) + '%';
  if (moistBar) moistBar.style.width = status.moisturePercent + '%';
  if (fertBar) fertBar.style.width = (100 - status.moisturePercent) + '%';

  // Update system status
  const systemStatusEl = document.querySelector('.card:nth-child(3) .small');
  if (systemStatusEl) {
    systemStatusEl.textContent = status.pump1Status ? 'Watering' : 
                                status.pump2Status ? 'Fertilizing' : 'Standby';
  }

  // Update status pill
  const statusPill = document.querySelector('.card:nth-child(3) .pill');
  if (statusPill) {
    if (status.pump1Status) {
      statusPill.textContent = 'Watering';
      statusPill.className = 'pill critical';
    } else if (status.pump2Status) {
      statusPill.textContent = 'Fertilizing';
      statusPill.className = 'pill critical';
    } else {
      statusPill.textContent = 'Ready';
      statusPill.className = 'pill';
    }
  }

  // Update auto mode button
  const autoToggle = document.getElementById('autoToggle');
  if (autoToggle) {
    autoToggle.textContent = status.autoMode ? 'Disable' : 'Enable';
  }
  
  // Sync countdown with actual pump status
  const startBtn = document.getElementById('startBtn');
  const countdownContainer = document.getElementById('countdownContainer');
  const countdownDisplay = document.getElementById('countdown');
  
  if ((status.pump1Status || status.pump2Status) && !countdownInterval) {
    // Pump is running but we don't have a countdown - sync with server
    if (startBtn && countdownContainer && countdownDisplay) {
      startBtn.style.display = 'none';
      countdownContainer.style.display = 'block';
      
      // Use server-provided remaining time if available
      if (status.wateringRemainingSeconds) {
        remainingTime = status.wateringRemainingSeconds;
        currentWateringType = status.wateringType || 'water';
        currentDurationUnit = 'seconds'; // Server always provides seconds
      } else {
        // Estimate remaining time
        const estimatedMinutes = 5; // Default fallback
        remainingTime = estimatedMinutes * 60;
        currentWateringType = status.pump1Status ? 'water' : 'fertilizer';
        currentDurationUnit = 'minutes';
      }
      
      updateCountdownDisplay();
      
      // Start countdown if not already running
      if (!countdownInterval) {
        countdownInterval = setInterval(() => {
          remainingTime--;
          updateCountdownDisplay();
          
          if (remainingTime <= 0) {
            stopCountdown();
          }
        }, 1000);
      }
    }
  } else if (!status.pump1Status && !status.pump2Status && countdownInterval) {
    // Pump stopped but countdown is still running - stop it
    stopCountdown();
  }
}

// Settings management
async function loadSettings() {
  // Try to load from localStorage first for immediate display
  const localSettings = storage.get(STORAGE_KEYS.SETTINGS);
  if (localSettings) {
    applySettingsToUI(localSettings);
  }

  // Then try to load from API
  const settings = await api.getSettings();
  if (settings) {
    applySettingsToUI(settings);
    // Save to localStorage as backup
    storage.set(STORAGE_KEYS.SETTINGS, settings);
  } else {
    console.log('Using default settings');
  }
}

function applySettingsToUI(settings) {
  const lowRange = document.getElementById('lowRange');
  const highRange = document.getElementById('highRange');
  const durRange = document.getElementById('durRange');
  const durUnitSelect = document.getElementById('durUnit');

  if (lowRange) lowRange.value = settings.lowThreshold || 30;
  if (highRange) highRange.value = settings.highThreshold || 70;
  if (durRange) durRange.value = settings.defaultDuration || 5;
  if (durUnitSelect) durUnitSelect.value = settings.defaultDurationUnit || 'minutes';

  updateSettingsUI();
}

// Settings UI update
function updateSettingsUI() {
  const lowRange = document.getElementById('lowRange');
  const highRange = document.getElementById('highRange');
  const durRange = document.getElementById('durRange');
  const durUnitSelect = document.getElementById('durUnit');

  if (!lowRange || !highRange || !durRange) return;

  const low = parseInt(lowRange.value);
  const high = parseInt(highRange.value);
  const dur = parseInt(durRange.value);
  const durUnit = durUnitSelect ? durUnitSelect.value : 'minutes';

  const lowVal = document.getElementById('lowVal');
  const highVal = document.getElementById('highVal');
  const durVal = document.getElementById('durVal');

  if (lowVal) lowVal.textContent = low + '%';
  if (highVal) highVal.textContent = high + '%';
  if (durVal) durVal.textContent = dur + ' ' + (durUnit === 'seconds' ? 'sec' : 'min');

  const lowProgress = document.getElementById('lowProgress');
  const highProgress = document.getElementById('highProgress');
  const durProgress = document.getElementById('durProgress');

  if (lowProgress) lowProgress.style.width = low + '%';
  if (highProgress) highProgress.style.width = high + '%';
  
  // Adjust duration progress based on unit
  if (durProgress) {
    if (durUnit === 'seconds') {
      durProgress.style.width = (dur / 300) * 100 + '%'; // Max 300 seconds (5 minutes)
    } else {
      durProgress.style.width = (dur / 60) * 100 + '%'; // Max 60 minutes
    }
  }
}

function setupSettings() {
  const lowRange = document.getElementById('lowRange');
  const highRange = document.getElementById('highRange');
  const durRange = document.getElementById('durRange');
  const durUnitSelect = document.getElementById('durUnit');
  const saveBtn = document.getElementById('saveBtn');

  if (lowRange && highRange && durRange) {
    [lowRange, highRange, durRange].forEach(slider => {
      slider.addEventListener('input', updateSettingsUI);
    });

    if (durUnitSelect) {
      durUnitSelect.addEventListener('change', function() {
        updateSettingsUI();
        updateDurationRange();
      });
    }

    function updateDurationRange() {
      if (!durRange) return;
      const unit = durUnitSelect ? durUnitSelect.value : 'minutes';
      
      if (unit === 'seconds') {
        durRange.min = 1;
        durRange.max = 300; // 5 minutes in seconds
        durRange.value = Math.min(parseInt(durRange.value), 300);
      } else {
        durRange.min = 1;
        durRange.max = 60; // 60 minutes
        durRange.value = Math.min(parseInt(durRange.value), 60);
      }
      updateSettingsUI();
    }

    // Ensure low threshold is always less than high threshold
    lowRange.addEventListener('change', function() {
      const low = parseInt(this.value);
      const high = parseInt(highRange.value);
      if (low >= high) {
        highRange.value = low + 1;
        updateSettingsUI();
      }
    });

    highRange.addEventListener('change', function() {
      const high = parseInt(this.value);
      const low = parseInt(lowRange.value);
      if (high <= low) {
        lowRange.value = high - 1;
        updateSettingsUI();
      }
    });

    // Initialize duration range
    updateDurationRange();
  }

  if (saveBtn) {
    saveBtn.addEventListener('click', async () => {
      const settings = {
        lowThreshold: parseInt(lowRange.value),
        highThreshold: parseInt(highRange.value),
        defaultDuration: parseInt(durRange.value),
        defaultDurationUnit: durUnitSelect ? durUnitSelect.value : 'minutes'
      };
      
      const result = await api.updateSettings(settings);
      if (!result.error) {
        // Also save to localStorage
        storage.set(STORAGE_KEYS.SETTINGS, settings);
        
        saveBtn.textContent = 'Saved!';
        setTimeout(() => {
          saveBtn.textContent = 'Save Settings';
        }, 2000);
      } else {
        alert('Failed to save settings. Check device connection.');
      }
    });
  }
}

// History page functions
async function loadHistory() {
  try {
    const history = await api.getHistory();
    const historyList = document.getElementById('historyList');
    
    if (!historyList) return;

    // Calculate and display statistics
    await calculateHistoryStats();

    // Check if history is empty or invalid
    if (!history || !Array.isArray(history) || history.length === 0) {
      historyList.innerHTML = `
        <div class="empty-state">
          <svg xmlns="http://www.w3.org/2000/svg" width="48" height="48" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1" stroke-linecap="round" stroke-linejoin="round" style="color: var(--muted); margin-bottom: 16px;">
            <path d="M12 6v6l4 2"></path><circle cx="12" cy="12" r="10"></circle>
          </svg>
          <div style="font-weight: 600; margin-bottom: 8px;">No History Yet</div>
          <div class="small" style="color: var(--muted);">Watering history will appear here</div>
        </div>
      `;
      return;
    }

    let html = '';
    
    // Sort history by timestamp (newest first)
    const sortedHistory = history.sort((a, b) => {
      const timeA = a.timestamp || 0;
      const timeB = b.timestamp || 0;
      return timeB - timeA;
    });

    sortedHistory.forEach(event => {
      // Handle different event types
      const eventType = event.type === 'manual_water' ? 'Manual Watering' : 
                       event.type === 'auto_water' ? 'Auto Watering' : 
                       event.type === 'manual_fertilizer' ? 'Manual Fertilizing' : 
                       event.type === 'scheduled_water' ? 'Scheduled Watering' :
                       event.type === 'scheduled_fertilizer' ? 'Scheduled Fertilizing' :
                       event.type === 'telegram_water' ? 'Telegram Watering' :
                       event.type === 'telegram_fertilizer' ? 'Telegram Fertilizing' : 'Watering';
      
      // Handle timestamp - could be milliseconds or seconds
      let timestamp;
      if (event.timestamp) {
        // Check if timestamp is in seconds (less than 1e12) or milliseconds
        if (event.timestamp < 1e12) {
          timestamp = new Date(event.timestamp * 1000); // Convert seconds to milliseconds
        } else {
          timestamp = new Date(event.timestamp); // Already in milliseconds
        }
      } else {
        timestamp = new Date(); // Fallback to current time
      }
      
      const timeString = timestamp.toLocaleString();
      
      // Handle duration display
      let durationDisplay = 'Unknown';
      if (event.duration && event.durationUnit) {
        durationDisplay = event.durationUnit === 'seconds' ? 
                         event.duration + ' sec' : 
                         event.duration + ' min';
      } else if (event.duration) {
        durationDisplay = event.duration + ' min'; // Default to minutes
      }
      
      // Handle moisture values safely
      const moistureBefore = event.moistureBefore !== undefined ? event.moistureBefore : 'N/A';
      const moistureAfter = event.moistureAfter !== undefined ? event.moistureAfter : 'N/A';
      
      html += `
        <div class="history-item">
          <div style="display: flex; justify-content: space-between; align-items: start;">
            <div>
              <div style="font-weight: 600;">${eventType}</div>
              <div class="small" style="color: var(--muted);">${timeString}</div>
            </div>
            <div style="text-align: right;">
              <div style="font-weight: 600;">${durationDisplay}</div>
              <div class="small" style="color: var(--muted);">Moisture: ${moistureBefore}% → ${moistureAfter}%</div>
            </div>
          </div>
        </div>
      `;
    });
    
    historyList.innerHTML = html;
  } catch (error) {
    console.error('Failed to load history:', error);
    const historyList = document.getElementById('historyList');
    if (historyList) {
      historyList.innerHTML = `
        <div class="empty-state">
          <svg xmlns="http://www.w3.org/2000/svg" width="48" height="48" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1" stroke-linecap="round" stroke-linejoin="round" style="color: var(--muted); margin-bottom: 16px;">
            <path d="M12 2v4"></path><path d="m12 18 4-4"></path><path d="m12 18-4-4"></path><circle cx="12" cy="12" r="10"></circle>
          </svg>
          <div style="font-weight: 600; margin-bottom: 8px;">Error Loading History</div>
          <div class="small" style="color: var(--muted);">Failed to load watering history</div>
        </div>
      `;
    }
  }
}

// Improved history statistics calculations
async function calculateHistoryStats() {
  try {
    const history = await api.getHistory();
    
    if (!history || !Array.isArray(history) || history.length === 0) {
      // No history data available
      updateStatsUI(0, '--:--', 0);
      return;
    }

    const now = new Date();
    const startOfToday = new Date(now.getFullYear(), now.getMonth(), now.getDate());
    const startOfWeek = new Date(now.getFullYear(), now.getMonth(), now.getDate() - now.getDay());
    
    let todayCount = 0;
    let weekCount = 0;
    let lastWateringTime = null;

    console.log('Processing history for stats:', history); // Debug log

    history.forEach(event => {
      // Skip events without timestamp
      if (!event.timestamp) {
        console.log('Skipping event without timestamp:', event);
        return;
      }

      // Handle timestamp conversion (could be seconds or milliseconds)
      let eventTime;
      if (event.timestamp < 1e12) {
        eventTime = new Date(event.timestamp * 1000); // Convert seconds to milliseconds
      } else {
        eventTime = new Date(event.timestamp); // Already in milliseconds
      }

      // Check if this is a watering event (any type that includes "water")
      const isWateringEvent = event.type && (
        event.type.includes('water') || 
        event.type.includes('Water') ||
        event.type === 'manual_water' ||
        event.type === 'auto_water' ||
        event.type === 'scheduled_water' ||
        event.type === 'telegram_water'
      );

      if (!isWateringEvent) {
        return; // Skip non-watering events
      }

      console.log('Watering event found:', event.type, 'at', eventTime); // Debug log

      // Count today's watering events
      if (eventTime >= startOfToday) {
        todayCount++;
        console.log('Added to today count. Total today:', todayCount); // Debug log
      }

      // Count this week's watering events
      if (eventTime >= startOfWeek) {
        weekCount++;
      }

      // Find the most recent watering event
      if (!lastWateringTime || eventTime > lastWateringTime) {
        lastWateringTime = eventTime;
      }
    });

    console.log('Final stats - Today:', todayCount, 'Week:', weekCount, 'Last:', lastWateringTime); // Debug log
    updateStatsUI(todayCount, lastWateringTime, weekCount);

  } catch (error) {
    console.error('Error calculating history stats:', error);
    // Set default values on error
    updateStatsUI(0, '--:--', 0);
  }
}

// Helper function to update the UI
function updateStatsUI(todayCount, lastWateringTime, weekCount) {
  const todayEl = document.getElementById('todayWatering');
  const weekEl = document.getElementById('weekWatering');
  const lastEl = document.getElementById('lastWatering');

  if (todayEl) todayEl.textContent = todayCount.toString();
  if (weekEl) weekEl.textContent = weekCount.toString();
  
  if (lastWateringTime && lastWateringTime !== '--:--') {
    const timeString = lastWateringTime.toLocaleTimeString([], { 
      hour: '2-digit', 
      minute: '2-digit' 
    });
    if (lastEl) lastEl.textContent = timeString;
  } else {
    if (lastEl) lastEl.textContent = '--:--';
  }
}

// Temporary debug function
async function debugHistoryData() {
  try {
    const history = await api.getHistory();
    console.log('=== HISTORY DEBUG ===');
    console.log('Total events:', history.length);
    
    if (history && history.length > 0) {
      history.forEach((event, index) => {
        console.log(`Event ${index}:`, {
          type: event.type,
          timestamp: event.timestamp,
          time: new Date(event.timestamp * 1000).toLocaleString(),
          duration: event.duration,
          moistureBefore: event.moistureBefore
        });
      });
    } else {
      console.log('No history data found');
    }
  } catch (error) {
    console.error('Debug error:', error);
  }
}

// Schedule management
function setupSchedulePage() {
  const addScheduleBtn = document.getElementById('addScheduleBtn');
  const scheduleList = document.getElementById('scheduleList');

  if (addScheduleBtn) {
    addScheduleBtn.addEventListener('click', showAddScheduleModal);
  }

  loadSchedules();
}

async function loadSchedules() {
  // First try to load from localStorage as backup
  const localSchedules = storage.get(STORAGE_KEYS.SCHEDULES, []);
  
  // Then try to load from API
  let schedules = [];
  try {
    schedules = await api.getSchedules();
    // Save the API schedules to localStorage as backup
    if (schedules && schedules.length > 0) {
      storage.set(STORAGE_KEYS.SCHEDULES, schedules);
    }
  } catch (error) {
    console.error('Failed to load schedules from API, using localStorage:', error);
    schedules = localSchedules;
  }

  const scheduleList = document.getElementById('scheduleList');
  
  if (!scheduleList) return;

  if (!schedules || schedules.length === 0) {
    scheduleList.innerHTML = `
      <div class="empty-state">
        <svg xmlns="http://www.w3.org/2000/svg" width="48" height="48" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1" stroke-linecap="round" stroke-linejoin="round" style="color: var(--muted); margin-bottom: 16px;">
          <path d="M8 2v4"></path><path d="M16 2v4"></path><rect width="18" height="18" x="3" y="4" rx="2"></rect><path d="M3 10h18"></path>
        </svg>
        <div style="font-weight: 600; margin-bottom: 8px;">No Schedules</div>
        <div class="small" style="color: var(--muted);">Add your first watering schedule to get started</div>
      </div>
    `;
    return;
  }

  let html = '';
  schedules.forEach(schedule => {
    const days = schedule.days.split(',').map(day => 
      `<div class="day-pill">${day.trim()}</div>`
    ).join('');
    
    const durationDisplay = schedule.durationUnit === 'seconds' ? 
                           schedule.duration + ' sec' : 
                           schedule.duration + ' min';
    
    // Format next execution time
    const now = new Date();
    const [hours, minutes] = schedule.time.split(':');
    const nextExecution = new Date();
    nextExecution.setHours(parseInt(hours), parseInt(minutes), 0, 0);
    
    if (nextExecution < now) {
      nextExecution.setDate(nextExecution.getDate() + 1);
    }
    
    const nextExecStr = nextExecution.toLocaleTimeString([], {hour: '2-digit', minute:'2-digit'});
    
    html += `
      <article class="schedule-card">
        <div class="schedule-left">
          <div class="time-bubble">${schedule.time}</div>
          <div class="schedule-meta">
            <div class="meta-top">
              <div class="pill ${schedule.active ? 'active' : 'inactive'}">${schedule.active ? 'Active' : 'Disabled'}</div>
              <div class="meta-small">${durationDisplay}</div>
            </div>
            <div class="duration-type">
              <div class="type-pill ${schedule.type.toLowerCase()}">${schedule.type}</div>
            </div>
            <div class="days">
              ${days}
            </div>
            <div class="small" style="color: var(--muted); margin-top: 8px;">
              Next: ${nextExecStr}
            </div>
          </div>
        </div>
        <div class="card-actions">
          <button class="btn-toggle ${schedule.active ? 'disable' : 'enable'}" onclick="toggleSchedule(${schedule.id}, ${!schedule.active})">
            ${schedule.active ? 'Disable' : 'Enable'}
          </button>
          <button class="btn-delete" onclick="deleteSchedule(${schedule.id})" title="Delete schedule">
            <svg xmlns="http://www.w3.org/2000/svg" width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">
              <path d="M10 11v6"></path><path d="M14 11v6"></path><path d="M19 6v14a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2V6"></path><path d="M3 6h18"></path><path d="M8 6V4a2 2 0 0 1 2-2h4a2 2 0 0 1 2 2v2"></path>
            </svg>
          </button>
        </div>
      </article>
    `;
  });
  
  scheduleList.innerHTML = html;
}

function showAddScheduleModal() {
  const modalHtml = `
    <div id="scheduleModal" style="position:fixed;top:0;left:0;width:100%;height:100%;background:rgba(0,0,0,0.5);display:flex;align-items:center;justify-content:center;z-index:1000;">
      <div style="background:white;padding:24px;border-radius:12px;width:90%;max-width:400px;">
        <h3 style="margin:0 0 16px 0;">Add Schedule</h3>
        
        <div style="margin-bottom:16px;">
          <label class="small" style="display:block;margin-bottom:8px;">Time</label>
          <input type="time" id="scheduleTime" class="input" value="08:00" style="width:100%;">
        </div>
        
        <div style="margin-bottom:16px;">
          <label class="small" style="display:block;margin-bottom:8px;">Duration</label>
          <div style="display:flex;gap:8px;">
            <input type="number" id="scheduleDuration" class="input" value="5" min="1" max="60" style="flex:1;">
            <select id="scheduleDurationUnit" class="input" style="width:100px;">
              <option value="minutes">Minutes</option>
              <option value="seconds">Seconds</option>
            </select>
          </div>
        </div>
        
        <div style="margin-bottom:16px;">
          <label class="small" style="display:block;margin-bottom:8px;">Type</label>
          <select id="scheduleType" class="input" style="width:100%;">
            <option value="Water">Water</option>
            <option value="Fertilizer">Fertilizer</option>
          </select>
        </div>
        
        <div style="margin-bottom:16px;">
          <label class="small" style="display:block;margin-bottom:8px;">Days</label>
          <div style="display:flex;flex-wrap:wrap;gap:8px;">
            ${['Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat', 'Sun'].map(day => `
              <label style="display:flex;align-items:center;gap:4px;">
                <input type="checkbox" value="${day}" style="margin:0;">
                <span class="small">${day}</span>
              </label>
            `).join('')}
          </div>
        </div>
        
        <div style="display:flex;gap:12px;justify-content:flex-end;">
          <button onclick="closeScheduleModal()" style="padding:8px 16px;border:1px solid #ddd;background:white;border-radius:6px;cursor:pointer;">Cancel</button>
          <button onclick="saveSchedule()" style="padding:8px 16px;background:#1e6ef5;color:white;border:none;border-radius:6px;cursor:pointer;">Save</button>
        </div>
      </div>
    </div>
  `;
  
  document.body.insertAdjacentHTML('beforeend', modalHtml);
}

function closeScheduleModal() {
  const modal = document.getElementById('scheduleModal');
  if (modal) {
    modal.remove();
  }
}

async function saveSchedule() {
  const time = document.getElementById('scheduleTime').value;
  const duration = parseInt(document.getElementById('scheduleDuration').value);
  const durationUnit = document.getElementById('scheduleDurationUnit').value;
  const type = document.getElementById('scheduleType').value;
  
  const dayCheckboxes = document.querySelectorAll('#scheduleModal input[type="checkbox"]:checked');
  const days = Array.from(dayCheckboxes).map(cb => cb.value).join(', ');
  
  if (!time || days.length === 0) {
    alert('Please fill in all fields');
    return;
  }
  
  // Validate time format
  const timeRegex = /^([0-1]?[0-9]|2[0-3]):[0-5][0-9]$/;
  if (!timeRegex.test(time)) {
    alert('Please enter a valid time in HH:MM format');
    return;
  }
  
  const schedule = {
    time: time,
    duration: duration,
    durationUnit: durationUnit,
    type: type,
    days: days,
    active: true
  };
  
  const result = await api.addSchedule(schedule);
  if (!result.error) {
    // Also save to localStorage as backup
    const currentSchedules = storage.get(STORAGE_KEYS.SCHEDULES, []);
    const newSchedule = { ...schedule, id: Date.now() }; // Generate temporary ID
    currentSchedules.push(newSchedule);
    storage.set(STORAGE_KEYS.SCHEDULES, currentSchedules);
    
    closeScheduleModal();
    loadSchedules();
    
    // Show success message
    showNotification('Schedule added successfully!', 'success');
  } else {
    // Save to localStorage even if API fails
    const currentSchedules = storage.get(STORAGE_KEYS.SCHEDULES, []);
    const newSchedule = { ...schedule, id: Date.now() };
    currentSchedules.push(newSchedule);
    storage.set(STORAGE_KEYS.SCHEDULES, currentSchedules);
    
    closeScheduleModal();
    loadSchedules();
    
    showNotification('Schedule saved locally (device offline)', 'info');
  }
}

async function toggleSchedule(id, active) {
  const schedules = await api.getSchedules();
  const schedule = schedules.find(s => s.id === id);
  
  if (schedule) {
    schedule.active = active;
    const result = await api.updateSchedule(schedule);
    if (!result.error) {
      loadSchedules();
    } else {
      alert('Failed to update schedule');
    }
  }
}

async function deleteSchedule(id) {
  if (confirm('Are you sure you want to delete this schedule?')) {
    const result = await api.deleteSchedule(id);
    if (!result.error) {
      loadSchedules();
    } else {
      alert('Failed to delete schedule');
    }
  }
}

// Add notification function
function showNotification(message, type = 'info') {
  const notification = document.createElement('div');
  notification.style.cssText = `
    position: fixed;
    top: 20px;
    right: 20px;
    padding: 12px 20px;
    background: ${type === 'success' ? '#10b981' : type === 'error' ? '#ef4444' : '#1e6ef5'};
    color: white;
    border-radius: 8px;
    z-index: 1000;
    box-shadow: 0 4px 12px rgba(0,0,0,0.1);
    animation: slideIn 0.3s ease;
  `;
  
  notification.textContent = message;
  document.body.appendChild(notification);
  
  setTimeout(() => {
    notification.style.animation = 'slideOut 0.3s ease';
    setTimeout(() => {
      if (notification.parentNode) document.body.removeChild(notification);
    }, 300);
  }, 3000);
}

// Add CSS animations
const style = document.createElement('style');
style.textContent = `
  @keyframes slideIn {
    from { transform: translateX(100%); opacity: 0; }
    to { transform: translateX(0); opacity: 1; }
  }
  @keyframes slideOut {
    from { transform: translateX(0); opacity: 1; }
    to { transform: translateX(100%); opacity: 0; }
  }
  .pill.inactive {
    background: #6b7280;
  }
  .type-pill.water {
    background: #1e6ef5;
    color: white;
  }
  .type-pill.fertilizer {
    background: #10b981;
    color: white;
  }
  .btn-toggle.disable {
    background: #ef4444;
  }
  .btn-toggle.enable {
    background: #10b981;
  }
`;
document.head.appendChild(style);

// Initialize based on current page
document.addEventListener('DOMContentLoaded', function() {
  // Load saved data first
  loadSavedTimes();
  checkPersistedCountdown(); // resume any persisted countdown
  
  // Dashboard page
  if (window.location.pathname.includes('dashboard.html') || window.location.pathname === '/') {
    setupManualControls();
    startRealTimeUpdates();
  }
  
  // Settings page
  if (window.location.pathname.includes('settings.html')) {
    setupSettings();
    loadSettings();
  }
  
  // History page
  if (window.location.pathname.includes('history.html')) {
    loadHistory();
  }
  
  // Schedule page
  if (window.location.pathname.includes('schedule.html')) {
    setupSchedulePage();
  }
});

// Stop updates when leaving page
window.addEventListener('beforeunload', function() {
  if (updateInterval) {
    clearInterval(updateInterval);
  }
  if (countdownInterval) {
    clearInterval(countdownInterval);
  }
});